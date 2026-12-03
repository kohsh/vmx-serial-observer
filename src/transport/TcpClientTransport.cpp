#include <vso/transport/TcpClientTransport.h>

#include <asio.hpp>

#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace vso::transport
{

namespace
{
constexpr size_t kReadBufferSize  = 1024u;
constexpr size_t kMaxQueuedWrites = 512u;
} // namespace

struct TcpClientTransport::Impl
{
    std::string               host;
    uint16_t                  port              = 0;
    bool                      autoReconnect     = false;
    std::chrono::milliseconds reconnectInterval = std::chrono::milliseconds(500);

    asio::io_context io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> workGuard;
    asio::ip::tcp::resolver              resolver{io};
    asio::ip::tcp::socket                socket{io};
    asio::steady_timer                     reconnectTimer{io};
    std::vector<asio::ip::tcp::endpoint>   pendingEndpoints;
    std::array<uint8_t, kReadBufferSize>   readBuf{};
    std::deque<std::vector<uint8_t>>     writeQueue;
    bool                                 writeInFlight  = false;
    bool                                 manualPause    = false;

    std::atomic<bool> running{false};
    std::atomic<bool> stopping{false};
    std::atomic<bool> connected{false};

    mutable std::mutex cbMutex;
    TransportCallbacks callbacks;
    std::thread        ioThread;

    Impl(std::string h, uint16_t p, bool reconnect, std::chrono::milliseconds interval)
        : host(std::move(h))
        , port(p)
        , autoReconnect(reconnect)
        , reconnectInterval(interval)
    {
    }

    TransportCallbacks copyCallbacks() const
    {
        std::lock_guard<std::mutex> lock(cbMutex);
        return callbacks;
    }

    void closeAllOnIoThread()
    {
        asio::error_code ec;
        resolver.cancel();
        reconnectTimer.cancel();
        if (socket.is_open())
        {
            socket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
            socket.close(ec);
        }
        writeQueue.clear();
        writeInFlight = false;
        connected.store(false, std::memory_order_release);
        workGuard.reset();
    }

    void scheduleReconnect()
    {
        if (stopping.load(std::memory_order_acquire) || !autoReconnect || manualPause)
        {
            return;
        }

        reconnectTimer.expires_after(reconnectInterval);
        reconnectTimer.async_wait(
            [this](const asio::error_code &ec)
            {
                if (ec || stopping.load(std::memory_order_acquire) || manualPause)
                {
                    return;
                }
                doConnect();
            });
    }

    void handleDisconnect(const std::string &reason, bool allowReconnect)
    {
        const bool wasConnected = connected.exchange(false, std::memory_order_acq_rel);

        asio::error_code ec;
        if (socket.is_open())
        {
            socket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
            socket.close(ec);
        }

        writeQueue.clear();
        writeInFlight = false;

        if (wasConnected && !stopping.load(std::memory_order_acquire))
        {
            auto cb = copyCallbacks();
            if (cb.onDisconnected)
            {
                cb.onDisconnected(reason);
            }
        }

        if (allowReconnect)
        {
            scheduleReconnect();
        }
    }

    void connectEndpoints(std::vector<asio::ip::tcp::endpoint> endpoints)
    {
        pendingEndpoints = std::move(endpoints);
        asio::async_connect(
            socket,
            pendingEndpoints,
            [this](const asio::error_code &connEc, const asio::ip::tcp::endpoint & /*ep*/)
            {
                if (stopping.load(std::memory_order_acquire) || manualPause)
                {
                    asio::error_code closeEc;
                    socket.close(closeEc);
                    return;
                }

                if (connEc)
                {
                    asio::error_code closeEc;
                    socket.close(closeEc);
                    if (autoReconnect)
                    {
                        scheduleReconnect();
                    }
                    else
                    {
                        auto cb = copyCallbacks();
                        if (cb.onDisconnected)
                        {
                            cb.onDisconnected(connEc.message());
                        }
                    }
                    return;
                }

                asio::error_code optEc;
                socket.set_option(asio::ip::tcp::no_delay(true), optEc);

                writeQueue.clear();
                writeInFlight = false;
                connected.store(true, std::memory_order_release);

                auto cb = copyCallbacks();
                if (cb.onConnected)
                {
                    cb.onConnected();
                }

                if (!stopping.load(std::memory_order_acquire) && connected.load(std::memory_order_acquire))
                {
                    doRead();
                }
            });
    }

    void doConnect()
    {
        if (stopping.load(std::memory_order_acquire) || connected.load(std::memory_order_acquire))
        {
            return;
        }

        // Fast path for IP literals (e.g. "127.0.0.1", "::1") — avoids DNS/mDNS lookup overhead.
        asio::error_code addrEc;
        const auto addr = asio::ip::make_address(host, addrEc);
        if (!addrEc)
        {
            connectEndpoints({asio::ip::tcp::endpoint(addr, port)});
            return;
        }

        resolver.async_resolve(
            host,
            std::to_string(port),
            [this](const asio::error_code &ec, const asio::ip::tcp::resolver::results_type &results)
            {
                if (stopping.load(std::memory_order_acquire) || manualPause)
                {
                    return;
                }

                if (ec)
                {
                    scheduleReconnect();
                    return;
                }

                std::vector<asio::ip::tcp::endpoint> endpoints;
                for (const auto &entry : results)
                {
                    endpoints.push_back(entry.endpoint());
                }
                connectEndpoints(endpoints);
            });
    }

    void doRead()
    {
        if (stopping.load(std::memory_order_acquire) || !connected.load(std::memory_order_acquire))
        {
            return;
        }

        socket.async_read_some(
            asio::buffer(readBuf),
            [this](const asio::error_code &ec, size_t bytesTransferred)
            {
                if (stopping.load(std::memory_order_acquire))
                {
                    return;
                }

                if (ec)
                {
                    handleDisconnect(ec == asio::error::eof ? "server disconnected" : ec.message(), !manualPause);
                    return;
                }

                if (bytesTransferred > 0u)
                {
                    auto cb = copyCallbacks();
                    if (cb.onBytesReceived)
                    {
                        cb.onBytesReceived(std::span<const uint8_t>(readBuf.data(), bytesTransferred));
                    }
                }

                doRead();
            });
    }

    void doWrite()
    {
        if (stopping.load(std::memory_order_acquire) ||
            !connected.load(std::memory_order_acquire) ||
            writeInFlight ||
            writeQueue.empty())
        {
            return;
        }

        writeInFlight = true;
        asio::async_write(
            socket,
            asio::buffer(writeQueue.front()),
            [this](const asio::error_code &ec, size_t /*bytesTransferred*/)
            {
                writeInFlight = false;

                if (stopping.load(std::memory_order_acquire))
                {
                    return;
                }

                if (ec)
                {
                    handleDisconnect(ec.message(), !manualPause);
                    return;
                }

                if (!writeQueue.empty())
                {
                    writeQueue.pop_front();
                }

                doWrite();
            });
    }
};

TcpClientTransport::TcpClientTransport(
    std::string               host,
    uint16_t                  port,
    bool                      autoReconnect,
    std::chrono::milliseconds reconnectInterval)
    : m_impl(std::make_unique<Impl>(std::move(host), port, autoReconnect, reconnectInterval))
{
}

TcpClientTransport::~TcpClientTransport()
{
    stop();
}

void
TcpClientTransport::setCallbacks(TransportCallbacks callbacks)
{
    std::lock_guard<std::mutex> lock(m_impl->cbMutex);
    m_impl->callbacks = std::move(callbacks);
}

bool
TcpClientTransport::start()
{
    if (m_impl->running.load(std::memory_order_acquire))
    {
        return true;
    }

    m_impl->io.restart();
    m_impl->workGuard.emplace(asio::make_work_guard(m_impl->io));
    m_impl->stopping.store(false, std::memory_order_release);
    m_impl->manualPause = false;
    m_impl->running.store(true, std::memory_order_release);

    asio::post(m_impl->io, [this]() { m_impl->doConnect(); });
    m_impl->ioThread = std::thread([this]() { m_impl->io.run(); });
    return true;
}

void
TcpClientTransport::stop()
{
    if (!m_impl->running.load(std::memory_order_acquire))
    {
        if (m_impl->ioThread.joinable() && (std::this_thread::get_id() != m_impl->ioThread.get_id()))
        {
            m_impl->ioThread.join();
        }
        return;
    }

    m_impl->stopping.store(true, std::memory_order_release);

    if (m_impl->ioThread.joinable() && (std::this_thread::get_id() == m_impl->ioThread.get_id()))
    {
        m_impl->closeAllOnIoThread();
        m_impl->running.store(false, std::memory_order_release);
        return;
    }

    asio::post(m_impl->io, [this]() { m_impl->closeAllOnIoThread(); });

    if (m_impl->ioThread.joinable())
    {
        m_impl->ioThread.join();
    }

    m_impl->running.store(false, std::memory_order_release);
}

bool
TcpClientTransport::send(std::span<const uint8_t> data)
{
    if (!m_impl->running.load(std::memory_order_acquire) ||
        m_impl->stopping.load(std::memory_order_acquire) ||
        !m_impl->connected.load(std::memory_order_acquire))
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(
        m_impl->io,
        [this, bytes = std::move(payload)]() mutable
        {
            if (m_impl->stopping.load(std::memory_order_acquire) ||
                !m_impl->connected.load(std::memory_order_acquire))
            {
                return;
            }
            if (m_impl->writeQueue.size() >= kMaxQueuedWrites)
            {
                return;
            }
            m_impl->writeQueue.push_back(std::move(bytes));
            m_impl->doWrite();
        });

    return true;
}

bool
TcpClientTransport::isConnected() const
{
    return m_impl->connected.load(std::memory_order_acquire);
}

std::string
TcpClientTransport::endpointDescription() const
{
    return "tcp://" + m_impl->host + ":" + std::to_string(m_impl->port);
}

void
TcpClientTransport::disconnect()
{
    if (!m_impl->running.load(std::memory_order_acquire))
    {
        return;
    }

    asio::post(
        m_impl->io,
        [this]()
        {
            m_impl->manualPause = true;
            m_impl->resolver.cancel();
            m_impl->reconnectTimer.cancel();
            m_impl->handleDisconnect("manual disconnect", false);
        });
}

void
TcpClientTransport::reconnect()
{
    if (!m_impl->running.load(std::memory_order_acquire))
    {
        return;
    }

    asio::post(
        m_impl->io,
        [this]()
        {
            m_impl->manualPause = false;
            m_impl->reconnectTimer.cancel();
            if (m_impl->connected.load(std::memory_order_acquire))
            {
                m_impl->handleDisconnect("reconnecting", false);
            }
            m_impl->doConnect();
        });
}

} // namespace vso::transport
