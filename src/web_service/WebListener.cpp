/**
 * @file WebListener.cpp
 * @ingroup vmxdeck_web_service
 * @brief Serves the web mixer page over HTTP and wire clients over
 *        WebSocket, on Crow.
 */

/* ==== Application Includes ================================================ */
#include "WebSocketTransport.h"

#include <vmxdeck/web_service/WebListener.h>

/* ==== Library Includes ==================================================== */
#include <crow.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <chrono>
#include <exception>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace vmxdeck::web_service
{

/* ==== Constants =========================================================== */

namespace
{
/** @brief How often Crow's thread checks for a stop request; `stop()` waits
 *         up to this long. */
constexpr std::chrono::milliseconds kStopPollInterval{20};
} // namespace

/* ==== Internal Types ====================================================== */

namespace
{

/** @brief Crow's own log lines go nowhere; failures surface through the API. */
class SilentLogger final : public crow::ILogHandler
{
  public:
    void log(
        const std::string & /*message*/,
        crow::LogLevel /*level*/
    ) override
    {
    }
};

} // namespace

struct WebListener::Impl
{
    WebListenerConfig config;
    AcceptHandler     onAccept;
    SilentLogger      logger;

    std::unique_ptr<crow::SimpleApp> pApp;
    std::future<void>                runResult;
    /** Set to stop the running app; its tick, on Crow's own thread, sees
     *  it and calls `stop()` there (Crow's `stop()` is not thread-safe). */
    std::shared_ptr<std::atomic<bool>> pStopRequested;
    std::atomic<bool>                  bListening{false};
    std::atomic<uint16_t>              boundPort{0U};

    /** Guards connections and lastError. */
    mutable std::mutex mutex;
    std::map<crow::websocket::connection *, std::shared_ptr<WebSocketTransport>>
                connections;
    std::string lastError;

    explicit Impl(
        WebListenerConfig cfg
    )
    : config(std::move(cfg))
    {
    }

    /** @brief Connections not yet closed; call with mutex held. */
    [[nodiscard]] size_t liveCountLocked() const;

    void buildRoutes(crow::SimpleApp &app);
    void serveAsset(const crow::request &req, crow::response &res) const;
};

/* ==== Public Function Implementations ===================================== */

WebListener::WebListener
(
    WebListenerConfig config
)
: m_pImpl(std::make_unique<Impl>(std::move(config)))
{
    crow::logger::setHandler(&m_pImpl->logger);
}

WebListener::~WebListener()
{
    try
    {
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

void
WebListener::setAcceptHandler
(
    AcceptHandler handler
)
{
    const std::scoped_lock lock(m_pImpl->mutex);
    m_pImpl->onAccept = std::move(handler);
}

bool
WebListener::start()
{
    if (m_pImpl->bListening.load())
    {
        return true;
    }
    auto pApp = std::make_unique<crow::SimpleApp>();
    pApp->loglevel(crow::LogLevel::Critical);
    // Crow would otherwise take SIGINT and SIGTERM for itself, stopping only
    // the web server and keeping them from the host process.
    pApp->signal_clear();
    pApp->bindaddr(m_pImpl->config.bindHost)
        .port(m_pImpl->config.port)
        .concurrency(2U)
        .timeout(30U);
    m_pImpl->buildRoutes(*pApp);

    auto *pRaw = pApp.get();
    // Crow's stop() writes state its acceptor thread reads and closes the
    // acceptor under it, so it must run on that thread: the tick timer's.
    auto pStopRequested = std::make_shared<std::atomic<bool>>(false);
    pApp->tick(
        kStopPollInterval,
        [pRaw, pStopRequested]
        {
            if (pStopRequested->load())
            {
                pRaw->stop();
            }
        }
    );
    auto        result = pRaw->run_async();
    std::string error;
    // Crow reports a failed bind only through run()'s result, so watch it
    // while waiting for the server to come up.
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(3);
    bool bStarted = false;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (result.wait_for(std::chrono::milliseconds(0)) ==
            std::future_status::ready)
        {
            try
            {
                result.get();
                error = "could not listen on " + m_pImpl->config.bindHost +
                        ":" + std::to_string(m_pImpl->config.port);
            }
            catch (const std::exception &e)
            {
                error = e.what();
            }
            break;
        }
        if (pRaw->wait_for_server_start(std::chrono::milliseconds(20)) ==
            std::cv_status::no_timeout)
        {
            bStarted = true;
            break;
        }
    }
    if (!bStarted)
    {
        if (error.empty())
        {
            error = "timed out starting the web server";
            pStopRequested->store(true);
            if (result.wait_for(std::chrono::seconds(1)) !=
                std::future_status::ready)
            {
                // No tick is running yet; nothing else touches the acceptor.
                pRaw->stop();
            }
            result.wait();
        }
        const std::scoped_lock lock(m_pImpl->mutex);
        m_pImpl->lastError = "web server on " + m_pImpl->config.bindHost + ":" +
                             std::to_string(m_pImpl->config.port) + ": " +
                             error;
        return false;
    }

    m_pImpl->boundPort.store(pRaw->port());
    m_pImpl->pApp           = std::move(pApp);
    m_pImpl->runResult      = std::move(result);
    m_pImpl->pStopRequested = std::move(pStopRequested);
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        m_pImpl->lastError.clear();
    }
    m_pImpl->bListening.store(true);
    return true;
}

void
WebListener::stop()
{
    if (!m_pImpl->bListening.exchange(false))
    {
        return;
    }
    std::vector<std::shared_ptr<WebSocketTransport>> live;
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        for (auto &[pConnection, pTransport] : m_pImpl->connections)
        {
            live.push_back(pTransport);
        }
    }
    for (const auto &pTransport : live)
    {
        pTransport->disconnect("server stopped listening");
    }
    m_pImpl->pStopRequested->store(true);
    m_pImpl->runResult.wait();
    m_pImpl->pApp.reset();
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        m_pImpl->connections.clear();
    }
    m_pImpl->boundPort.store(0U);
}

bool
WebListener::isListening() const
{
    return m_pImpl->bListening.load();
}

uint16_t
WebListener::boundPort() const
{
    return m_pImpl->boundPort.load();
}

std::string
WebListener::endpointDescription() const
{
    return "http://" + m_pImpl->config.bindHost + ":" +
           std::to_string(boundPort());
}

std::string
WebListener::lastError() const
{
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->lastError;
}

size_t
WebListener::connectionCount() const
{
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->liveCountLocked();
}

/* ==== Private Function Implementations ==================================== */

size_t
WebListener::Impl::liveCountLocked() const
{
    size_t count = 0U;
    for (const auto &[pConnection, pTransport] : connections)
    {
        if (!pTransport->isClosed())
        {
            ++count;
        }
    }
    return count;
}

void
WebListener::Impl::buildRoutes
(
    crow::SimpleApp &app
)
{
    CROW_WEBSOCKET_ROUTE(app, "/ws")
        .onaccept(
            [this](const crow::request & /*req*/, void ** /*ppUserData*/)
            {
                const std::scoped_lock lock(mutex);
                return liveCountLocked() < config.maxConnections;
            }
        )
        .onopen(
            [this](crow::websocket::connection &conn)
            {
                const auto pTransport = std::make_shared<WebSocketTransport>(
                    &conn, "ws://" + conn.get_remote_ip() + ":" +
                               std::to_string(conn.get_remote_port())
                );
                AcceptHandler handler;
                {
                    const std::scoped_lock lock(mutex);
                    // Forget connections that have ended.
                    std::erase_if(
                        connections, [](const auto &entry)
                        { return entry.second->isClosed(); }
                    );
                    connections[&conn] = pTransport;
                    handler            = onAccept;
                }
                if (handler)
                {
                    handler(pTransport);
                }
            }
        )
        .onmessage(
            [this](
                crow::websocket::connection &conn, const std::string &data,
                bool bIsBinary
            )
            {
                if (!bIsBinary)
                {
                    return; // The wire protocol is binary only.
                }
                std::shared_ptr<WebSocketTransport> pTransport;
                {
                    const std::scoped_lock lock(mutex);
                    const auto             it = connections.find(&conn);
                    if (it != connections.end())
                    {
                        pTransport = it->second;
                    }
                }
                if (pTransport)
                {
                    pTransport->onBinary(data);
                }
            }
        )
        .onclose(
            [this](
                crow::websocket::connection &conn, const std::string &reason,
                uint16_t /*code*/
            )
            {
                std::shared_ptr<WebSocketTransport> pTransport;
                {
                    const std::scoped_lock lock(mutex);
                    const auto             it = connections.find(&conn);
                    if (it != connections.end())
                    {
                        pTransport = it->second;
                        connections.erase(it);
                    }
                }
                if (pTransport)
                {
                    pTransport->onClosed(reason);
                }
            }
        );

    CROW_CATCHALL_ROUTE(app)
    ([this](const crow::request &req, crow::response &res)
     { serveAsset(req, res); });
}

void
WebListener::Impl::serveAsset
(
    const crow::request &req,
    crow::response      &res
) const
{
    std::string_view path = req.url;
    if (path == "/")
    {
        path = "/index.html";
    }
    const auto asset = config.assets ? config.assets(path) : std::nullopt;
    if ((req.method != crow::HTTPMethod::Get) &&
        (req.method != crow::HTTPMethod::Head))
    {
        res.code = 405;
    }
    else if (!asset)
    {
        res.code = 404;
        res.set_header("Content-Type", "text/plain; charset=utf-8");
        res.body = "Not found";
    }
    else
    {
        res.code = 200;
        res.set_header("Content-Type", std::string(asset->contentType));
        res.set_header("Cache-Control", "no-cache");
        res.body = std::string(asset->body);
    }
    // Crow ends the response once the catch-all handler returns.
}

} // namespace vmxdeck::web_service
