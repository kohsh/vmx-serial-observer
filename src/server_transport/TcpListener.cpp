/**
 * @file TcpListener.cpp
 * @ingroup vmxdeck_server_transport
 * @brief Multi-client Standalone Asio TCP listener.
 */

/* ==== Application Includes ================================================ */
#include "TcpConnectionTransport.h"
#include <vmxdeck/server_transport/TcpListener.h>

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace vmxdeck::server_transport
{

/* ==== Internal Types ====================================================== */

struct TcpListener::Impl
{
    TcpListenerConfig config;

    asio::io_context io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>>
                            workGuard;
    asio::ip::tcp::acceptor acceptor{io};
    std::thread             ioThread;
    std::atomic<bool>       bListening{false};
    std::atomic<bool>       bStopping{false};
    std::atomic<uint16_t>   boundPort{0U};

    mutable std::mutex                                 mutex;
    AcceptHandler                                      onAccept;
    std::vector<std::weak_ptr<TcpConnectionTransport>> connections;

    explicit Impl(
        TcpListenerConfig cfg
    )
    : config(std::move(cfg))
    {
    }

    void doAccept();
    void closeAcceptor();
    /** @brief Drops ended connections; returns the live ones. */
    std::vector<std::shared_ptr<TcpConnectionTransport>> liveLocked();
};

/* ==== Public Function Implementations ===================================== */

TcpListener::TcpListener
(
    TcpListenerConfig config
)
: m_pImpl(std::make_unique<Impl>(std::move(config)))
{
}

TcpListener::~TcpListener()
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
TcpListener::setAcceptHandler
(
    AcceptHandler handler
)
{
    const std::scoped_lock lock(m_pImpl->mutex);
    m_pImpl->onAccept = std::move(handler);
}

bool
TcpListener::start()
{
    if (m_pImpl->bListening.load(std::memory_order_acquire))
    {
        return true;
    }
    asio::error_code ec;
    const auto addr = asio::ip::make_address(m_pImpl->config.bindHost, ec);
    if (ec)
    {
        return false;
    }
    const asio::ip::tcp::endpoint ep(addr, m_pImpl->config.port);

    m_pImpl->io.restart();
    m_pImpl->workGuard.emplace(asio::make_work_guard(m_pImpl->io));
    m_pImpl->bStopping.store(false, std::memory_order_release);
    m_pImpl->acceptor.open(ep.protocol(), ec);
    if (!ec)
    {
        m_pImpl->acceptor.set_option(
            asio::socket_base::reuse_address(true), ec
        );
        m_pImpl->acceptor.bind(ep, ec);
    }
    if (!ec)
    {
        m_pImpl->acceptor.listen(asio::socket_base::max_listen_connections, ec);
    }
    if (ec)
    {
        m_pImpl->closeAcceptor();
        m_pImpl->workGuard.reset();
        return false;
    }
    m_pImpl->boundPort.store(
        m_pImpl->acceptor.local_endpoint().port(), std::memory_order_release
    );
    m_pImpl->bListening.store(true, std::memory_order_release);
    m_pImpl->doAccept();
    m_pImpl->ioThread = std::thread([this] { m_pImpl->io.run(); });
    return true;
}

void
TcpListener::stop()
{
    if (!m_pImpl->bListening.exchange(false, std::memory_order_acq_rel))
    {
        return;
    }
    m_pImpl->bStopping.store(true, std::memory_order_release);
    asio::post(
        m_pImpl->io,
        [this]
        {
            m_pImpl->closeAcceptor();
            m_pImpl->workGuard.reset();
        }
    );
    if (m_pImpl->ioThread.joinable())
    {
        m_pImpl->ioThread.join();
    }

    std::vector<std::shared_ptr<TcpConnectionTransport>> live;
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        live = m_pImpl->liveLocked();
        m_pImpl->connections.clear();
    }
    for (const auto &pConnection : live)
    {
        pConnection->disconnect("server stopped listening");
    }
}

bool
TcpListener::isListening() const
{
    return m_pImpl->bListening.load(std::memory_order_acquire);
}

uint16_t
TcpListener::boundPort() const
{
    return m_pImpl->boundPort.load(std::memory_order_acquire);
}

std::string
TcpListener::endpointDescription() const
{
    uint16_t port = boundPort();
    if (port == 0U)
    {
        port = m_pImpl->config.port;
    }
    return "tcp://" + m_pImpl->config.bindHost + ":" + std::to_string(port);
}

size_t
TcpListener::connectionCount() const
{
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->liveLocked().size();
}

/* ==== Private Function Implementations ==================================== */

void
TcpListener::Impl::doAccept()
{
    if (bStopping.load(std::memory_order_acquire) || !acceptor.is_open())
    {
        return;
    }
    // Accept straight onto the new connection's own io_context.
    const auto pPending = std::make_shared<TcpConnectionTransport>();
    acceptor.async_accept(
        pPending->io(),
        [this,
         pPending](const asio::error_code &ec, asio::ip::tcp::socket socket)
        {
            if (bStopping.load(std::memory_order_acquire))
            {
                return;
            }
            if (!ec)
            {
                AcceptHandler handler;
                bool          bAccepted = false;
                {
                    const std::scoped_lock lock(mutex);
                    if (liveLocked().size() < config.maxConnections)
                    {
                        connections.push_back(pPending);
                        handler   = onAccept;
                        bAccepted = true;
                    }
                }
                if (bAccepted)
                {
                    // stop() joins this thread before touching connections,
                    // so adopting outside the lock cannot race it.
                    pPending->adoptSocket(std::move(socket));
                    if (handler)
                    {
                        handler(pPending);
                    }
                }
                else
                {
                    asio::error_code closeEc;
                    socket.close(closeEc); // over the cap
                }
            }
            doAccept();
        }
    );
}

void
TcpListener::Impl::closeAcceptor()
{
    asio::error_code ec;
    if (acceptor.is_open())
    {
        acceptor.cancel(ec);
        acceptor.close(ec);
    }
}

std::vector<std::shared_ptr<TcpConnectionTransport>>
TcpListener::Impl::liveLocked()
{
    std::vector<std::shared_ptr<TcpConnectionTransport>> live;
    std::erase_if(
        connections,
        [&live](const std::weak_ptr<TcpConnectionTransport> &pWeak)
        {
            const auto pConnection = pWeak.lock();
            if (!pConnection || pConnection->isClosed())
            {
                return true;
            }
            live.push_back(pConnection);
            return false;
        }
    );
    return live;
}

} // namespace vmxdeck::server_transport
