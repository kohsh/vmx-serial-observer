/**
 * @file TcpServerTransport.cpp
 * @brief Single-client Standalone Asio TCP server transport implementation.
 */
#include <vso/server_transport/TcpServerTransport.h>

#include <asio.hpp>

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace vso::server_transport
{

namespace
{
constexpr size_t kReadBufferSize  = 1024u;
constexpr size_t kMaxQueuedWrites = 512u;
} // namespace

struct TcpServerTransport::Impl
{
    std::string bindHost;
    uint16_t    requestedPort = 0;

    asio::io_context                                                        io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> workGuard;
    asio::ip::tcp::acceptor                                  acceptor{io};
    asio::ip::tcp::socket                                    clientSocket{io};
    std::array<uint8_t, kReadBufferSize>                     readBuf{};
    std::deque<std::vector<uint8_t>>                         writeQueue;
    bool                                                     writeInFlight = false;

    std::atomic<uint16_t> boundPort{0};
    std::atomic<bool>     running{false};
    std::atomic<bool>     stopping{false};
    std::atomic<bool>     connected{false};

    mutable std::mutex      flushMutex;
    std::condition_variable flushCv;
    size_t                  pendingWrites = 0u;

    mutable std::mutex cbMutex;
    TransportCallbacks callbacks;
    std::thread        ioThread;

    Impl(std::string host, uint16_t port)
        : bindHost(std::move(host))
        , requestedPort(port)
    {
    }

    TransportCallbacks copyCallbacks() const
    {
        std::lock_guard<std::mutex> lock(cbMutex);
        return callbacks;
    }

    void clearPendingWritesAndNotify()
    {
        {
            std::lock_guard<std::mutex> lock(flushMutex);
            pendingWrites = 0u;
        }
        flushCv.notify_all();
    }

    void decrementPendingWrite()
    {
        bool empty = false;
        {
            std::lock_guard<std::mutex> lock(flushMutex);
            if (pendingWrites > 0u)
            {
                pendingWrites--;
            }
            empty = (pendingWrites == 0u);
        }
        if (empty)
        {
            flushCv.notify_all();
        }
    }

    void closeAllOnIoThread()
    {
        asio::error_code ec;
        if (acceptor.is_open())
        {
            acceptor.cancel(ec);
            acceptor.close(ec);
        }
        if (clientSocket.is_open())
        {
            clientSocket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
            clientSocket.close(ec);
        }
        writeQueue.clear();
        writeInFlight = false;
        connected.store(false, std::memory_order_release);
        clearPendingWritesAndNotify();
        workGuard.reset();
    }

    void handleClientDisconnect(const std::string &reason)
    {
        if (!connected.exchange(false, std::memory_order_acq_rel))
        {
            return;
        }

        asio::error_code ec;
        if (clientSocket.is_open())
        {
            clientSocket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
            clientSocket.close(ec);
        }

        writeQueue.clear();
        writeInFlight = false;
        clearPendingWritesAndNotify();

        if (!stopping.load(std::memory_order_acquire))
        {
            auto cb = copyCallbacks();
            if (cb.onDisconnected)
            {
                cb.onDisconnected(reason);
            }
        }
    }

    void doAccept()
    {
        if (stopping.load(std::memory_order_acquire) || !acceptor.is_open())
        {
            return;
        }

        acceptor.async_accept(
            [this](const asio::error_code &ec, asio::ip::tcp::socket incoming)
            {
                if (stopping.load(std::memory_order_acquire))
                {
                    return;
                }

                if (!ec)
                {
                    if (connected.load(std::memory_order_acquire))
                    {
                        // Single-client transport: reject extra simultaneous connections cleanly.
                        asio::error_code closeEc;
                        incoming.close(closeEc);
                    }
                    else
                    {
                        asio::error_code optEc;
                        incoming.set_option(asio::ip::tcp::no_delay(true), optEc);

                        clientSocket  = std::move(incoming);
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
                    }
                }

                doAccept();
            });
    }

    void doRead()
    {
        if (stopping.load(std::memory_order_acquire) || !connected.load(std::memory_order_acquire))
        {
            return;
        }

        clientSocket.async_read_some(
            asio::buffer(readBuf),
            [this](const asio::error_code &ec, size_t bytesTransferred)
            {
                if (stopping.load(std::memory_order_acquire))
                {
                    return;
                }

                if (ec)
                {
                    handleClientDisconnect(ec == asio::error::eof ? "client disconnected" : ec.message());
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
        auto activeBuf = std::make_shared<std::vector<uint8_t>>(std::move(writeQueue.front()));
        writeQueue.pop_front();

        asio::async_write(
            clientSocket,
            asio::buffer(*activeBuf),
            [this, activeBuf](const asio::error_code &ec, size_t /*bytesTransferred*/)
            {
                writeInFlight = false;
                decrementPendingWrite();

                if (stopping.load(std::memory_order_acquire))
                {
                    return;
                }

                if (ec)
                {
                    handleClientDisconnect(ec.message());
                    return;
                }

                doWrite();
            });
    }
};

TcpServerTransport::TcpServerTransport(std::string bindHost, uint16_t port)
    : m_impl(std::make_unique<Impl>(std::move(bindHost), port))
{
}

TcpServerTransport::~TcpServerTransport()
{
    stop();
}

void
TcpServerTransport::setCallbacks(TransportCallbacks callbacks)
{
    std::lock_guard<std::mutex> lock(m_impl->cbMutex);
    m_impl->callbacks = std::move(callbacks);
}

bool
TcpServerTransport::start()
{
    if (m_impl->running.load(std::memory_order_acquire))
    {
        return true;
    }

    asio::error_code ec;
    auto addr = asio::ip::make_address(m_impl->bindHost, ec);
    if (ec)
    {
        return false;
    }

    asio::ip::tcp::endpoint ep(addr, m_impl->requestedPort);

    m_impl->io.restart();
    m_impl->workGuard.emplace(asio::make_work_guard(m_impl->io));
    m_impl->stopping.store(false, std::memory_order_release);

    m_impl->acceptor.open(ep.protocol(), ec);
    if (ec)
    {
        return false;
    }

    m_impl->acceptor.set_option(asio::socket_base::reuse_address(true), ec);
    m_impl->acceptor.bind(ep, ec);
    if (ec)
    {
        asio::error_code closeEc;
        m_impl->acceptor.close(closeEc);
        return false;
    }

    m_impl->acceptor.listen(asio::socket_base::max_listen_connections, ec);
    if (ec)
    {
        asio::error_code closeEc;
        m_impl->acceptor.close(closeEc);
        return false;
    }

    m_impl->boundPort.store(m_impl->acceptor.local_endpoint().port(), std::memory_order_release);
    m_impl->running.store(true, std::memory_order_release);

    m_impl->doAccept();

    m_impl->ioThread = std::thread([this]() { m_impl->io.run(); });
    return true;
}

void
TcpServerTransport::stop()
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
TcpServerTransport::send(std::span<const uint8_t> data)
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

    {
        std::lock_guard<std::mutex> lock(m_impl->flushMutex);
        m_impl->pendingWrites++;
    }

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(
        m_impl->io,
        [this, bytes = std::move(payload)]() mutable
        {
            if (m_impl->stopping.load(std::memory_order_acquire) ||
                !m_impl->connected.load(std::memory_order_acquire))
            {
                m_impl->decrementPendingWrite();
                return;
            }
            if (m_impl->writeQueue.size() >= kMaxQueuedWrites)
            {
                m_impl->decrementPendingWrite();
                return;
            }
            m_impl->writeQueue.push_back(std::move(bytes));
            m_impl->doWrite();
        });

    return true;
}

void
TcpServerTransport::flush(std::chrono::milliseconds timeout)
{
    if (!m_impl->running.load(std::memory_order_acquire) ||
        !m_impl->connected.load(std::memory_order_acquire))
    {
        return;
    }
    if (m_impl->ioThread.joinable() && (std::this_thread::get_id() == m_impl->ioThread.get_id()))
    {
        return;
    }

    std::unique_lock<std::mutex> lock(m_impl->flushMutex);
    (void)m_impl->flushCv.wait_for(
        lock,
        timeout,
        [this]()
        {
            return (m_impl->pendingWrites == 0u) ||
                   m_impl->stopping.load(std::memory_order_acquire) ||
                   !m_impl->connected.load(std::memory_order_acquire);
        });
}

bool
TcpServerTransport::isConnected() const
{
    return m_impl->connected.load(std::memory_order_acquire);
}

std::string
TcpServerTransport::endpointDescription() const
{
    uint16_t port = m_impl->boundPort.load(std::memory_order_acquire);
    if (port == 0u)
    {
        port = m_impl->requestedPort;
    }
    return "tcp://" + m_impl->bindHost + ":" + std::to_string(port);
}

uint16_t
TcpServerTransport::boundPort() const
{
    return m_impl->boundPort.load(std::memory_order_acquire);
}

} // namespace vso::server_transport
