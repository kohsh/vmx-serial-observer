/**
 * @file TcpServerTransport.cpp
 * @brief Single-client Standalone Asio TCP server transport implementation.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/server_transport/TcpServerTransport.h>

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <asio.hpp>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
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

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

namespace
{

constexpr size_t kReadBufferSize  = 1024U;
constexpr size_t kMaxQueuedWrites = 512U;

} // namespace

struct TcpServerTransport::Impl
{
    std::string bindHost;
    uint16_t    requestedPort = 0U;

    asio::io_context io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>>
                                         workGuard;
    asio::ip::tcp::acceptor              acceptor{io};
    asio::ip::tcp::socket                clientSocket{io};
    std::array<uint8_t, kReadBufferSize> readBuf{};
    std::deque<std::vector<uint8_t>>     writeQueue;
    bool                                 bWriteInFlight = false;

    std::atomic<uint16_t> boundPort{0U};
    std::atomic<bool>     bRunning{false};
    std::atomic<bool>     bStopping{false};
    std::atomic<bool>     bConnected{false};

    mutable std::mutex      flushMutex;
    std::condition_variable flushCv;
    size_t                  pendingWrites = 0U;

    using WriteKickFn = void (*)(Impl *);

    mutable std::mutex cbMutex;
    TransportCallbacks callbacks;
    std::thread        ioThread;
    WriteKickFn        pKickWrite = &Impl::kickWrite;

    Impl(std::string host, uint16_t port);

    [[nodiscard]] TransportCallbacks copyCallbacks() const;
    void                             clearPendingWritesAndNotify();
    void                             decrementPendingWrite();
    void                             closeAllOnIoThread();
    void        handleClientDisconnect(const std::string &reason);
    void        doAccept();
    void        doRead();
    void        doWrite();
    static void kickWrite(Impl *pSelf);
};

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

TcpServerTransport::TcpServerTransport(std::string bindHost, uint16_t port)
    : m_pImpl(std::make_unique<Impl>(std::move(bindHost), port))
{
}

TcpServerTransport::~TcpServerTransport()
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

void TcpServerTransport::setCallbacks(TransportCallbacks callbacks)
{
    const std::scoped_lock lock(m_pImpl->cbMutex);
    m_pImpl->callbacks = std::move(callbacks);
}

bool TcpServerTransport::start()
{
    if (m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        return true;
    }

    asio::error_code ec;
    const auto       addr = asio::ip::make_address(m_pImpl->bindHost, ec);
    if (ec)
    {
        return false;
    }

    const asio::ip::tcp::endpoint ep(addr, m_pImpl->requestedPort);

    m_pImpl->io.restart();
    m_pImpl->workGuard.emplace(asio::make_work_guard(m_pImpl->io));
    m_pImpl->bStopping.store(false, std::memory_order_release);

    m_pImpl->acceptor.open(ep.protocol(), ec);
    if (ec)
    {
        return false;
    }

    m_pImpl->acceptor.set_option(asio::socket_base::reuse_address(true), ec);
    m_pImpl->acceptor.bind(ep, ec);
    if (ec)
    {
        asio::error_code closeEc;
        m_pImpl->acceptor.close(closeEc);
        return false;
    }

    m_pImpl->acceptor.listen(asio::socket_base::max_listen_connections, ec);
    if (ec)
    {
        asio::error_code closeEc;
        m_pImpl->acceptor.close(closeEc);
        return false;
    }

    m_pImpl->boundPort.store(m_pImpl->acceptor.local_endpoint().port(),
                             std::memory_order_release);
    m_pImpl->bRunning.store(true, std::memory_order_release);

    m_pImpl->doAccept();

    m_pImpl->ioThread = std::thread([this] { m_pImpl->io.run(); });
    return true;
}

void TcpServerTransport::stop()
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        if (m_pImpl->ioThread.joinable() &&
            (std::this_thread::get_id() != m_pImpl->ioThread.get_id()))
        {
            m_pImpl->ioThread.join();
        }
        return;
    }

    m_pImpl->bStopping.store(true, std::memory_order_release);

    if (m_pImpl->ioThread.joinable() &&
        (std::this_thread::get_id() == m_pImpl->ioThread.get_id()))
    {
        m_pImpl->closeAllOnIoThread();
        m_pImpl->bRunning.store(false, std::memory_order_release);
        return;
    }

    asio::post(m_pImpl->io, [this] { m_pImpl->closeAllOnIoThread(); });

    if (m_pImpl->ioThread.joinable())
    {
        m_pImpl->ioThread.join();
    }

    m_pImpl->bRunning.store(false, std::memory_order_release);
}

bool TcpServerTransport::send(std::span<const uint8_t> data)
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire) ||
        m_pImpl->bStopping.load(std::memory_order_acquire) ||
        !m_pImpl->bConnected.load(std::memory_order_acquire))
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    {
        const std::scoped_lock lock(m_pImpl->flushMutex);
        m_pImpl->pendingWrites++;
    }

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(m_pImpl->io,
               [this, bytes = std::move(payload)]() mutable
               {
                   if (m_pImpl->bStopping.load(std::memory_order_acquire) ||
                       !m_pImpl->bConnected.load(std::memory_order_acquire))
                   {
                       m_pImpl->decrementPendingWrite();
                       return;
                   }
                   if (m_pImpl->writeQueue.size() >= kMaxQueuedWrites)
                   {
                       m_pImpl->decrementPendingWrite();
                       return;
                   }
                   m_pImpl->writeQueue.push_back(std::move(bytes));
                   m_pImpl->doWrite();
               });

    return true;
}

void TcpServerTransport::flush(std::chrono::milliseconds timeout)
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire) ||
        !m_pImpl->bConnected.load(std::memory_order_acquire))
    {
        return;
    }
    if (m_pImpl->ioThread.joinable() &&
        (std::this_thread::get_id() == m_pImpl->ioThread.get_id()))
    {
        return;
    }

    std::unique_lock<std::mutex> lock(m_pImpl->flushMutex);
    (void)m_pImpl->flushCv.wait_for(
        lock, timeout,
        [this]
        {
            return (m_pImpl->pendingWrites == 0U) ||
                   m_pImpl->bStopping.load(std::memory_order_acquire) ||
                   !m_pImpl->bConnected.load(std::memory_order_acquire);
        });
}

bool TcpServerTransport::isConnected() const
{
    return m_pImpl->bConnected.load(std::memory_order_acquire);
}

std::string TcpServerTransport::endpointDescription() const
{
    uint16_t port = m_pImpl->boundPort.load(std::memory_order_acquire);
    if (port == 0U)
    {
        port = m_pImpl->requestedPort;
    }
    return "tcp://" + m_pImpl->bindHost + ":" + std::to_string(port);
}

uint16_t TcpServerTransport::boundPort() const
{
    return m_pImpl->boundPort.load(std::memory_order_acquire);
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

TcpServerTransport::Impl::Impl(std::string host, uint16_t port)
    : bindHost(std::move(host)), requestedPort(port)
{
}

TransportCallbacks TcpServerTransport::Impl::copyCallbacks() const
{
    const std::scoped_lock lock(cbMutex);
    return callbacks;
}

void TcpServerTransport::Impl::clearPendingWritesAndNotify()
{
    {
        const std::scoped_lock lock(flushMutex);
        pendingWrites = 0U;
    }
    flushCv.notify_all();
}

void TcpServerTransport::Impl::decrementPendingWrite()
{
    bool bEmpty = false;
    {
        const std::scoped_lock lock(flushMutex);
        if (pendingWrites > 0U)
        {
            pendingWrites--;
        }
        bEmpty = (pendingWrites == 0U);
    }
    if (bEmpty)
    {
        flushCv.notify_all();
    }
}

void TcpServerTransport::Impl::closeAllOnIoThread()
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
    bWriteInFlight = false;
    bConnected.store(false, std::memory_order_release);
    clearPendingWritesAndNotify();
    workGuard.reset();
}

void TcpServerTransport::Impl::handleClientDisconnect(const std::string &reason)
{
    if (!bConnected.exchange(false, std::memory_order_acq_rel))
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
    bWriteInFlight = false;
    clearPendingWritesAndNotify();

    if (!bStopping.load(std::memory_order_acquire))
    {
        const auto cb = copyCallbacks();
        if (cb.onDisconnected)
        {
            cb.onDisconnected(reason);
        }
    }
}

void TcpServerTransport::Impl::doAccept()
{
    if (bStopping.load(std::memory_order_acquire) || !acceptor.is_open())
    {
        return;
    }

    acceptor.async_accept(
        [this](const asio::error_code &ec, asio::ip::tcp::socket incoming)
        {
            if (bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (!ec)
            {
                if (bConnected.load(std::memory_order_acquire))
                {
                    // Single-client transport: reject extra simultaneous
                    // connections cleanly.
                    asio::error_code closeEc;
                    incoming.close(closeEc);
                }
                else
                {
                    asio::error_code optEc;
                    incoming.set_option(asio::ip::tcp::no_delay(true), optEc);

                    clientSocket = std::move(incoming);
                    writeQueue.clear();
                    bWriteInFlight = false;
                    bConnected.store(true, std::memory_order_release);

                    const auto cb = copyCallbacks();
                    if (cb.onConnected)
                    {
                        cb.onConnected();
                    }

                    if (!bStopping.load(std::memory_order_acquire) &&
                        bConnected.load(std::memory_order_acquire))
                    {
                        doRead();
                    }
                }
            }

            doAccept();
        });
}

void TcpServerTransport::Impl::doRead()
{
    if (bStopping.load(std::memory_order_acquire) ||
        !bConnected.load(std::memory_order_acquire))
    {
        return;
    }

    clientSocket.async_read_some(
        asio::buffer(readBuf),
        [this](const asio::error_code &ec, size_t bytesTransferred)
        {
            if (bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (ec)
            {
                handleClientDisconnect(ec == asio::error::eof
                                           ? "client disconnected"
                                           : ec.message());
                return;
            }

            if (bytesTransferred > 0U)
            {
                const auto cb = copyCallbacks();
                if (cb.onBytesReceived)
                {
                    cb.onBytesReceived(std::span<const uint8_t>(
                        readBuf.data(), bytesTransferred));
                }
            }

            doRead();
        });
}

void TcpServerTransport::Impl::doWrite()
{
    if (bStopping.load(std::memory_order_acquire) ||
        !bConnected.load(std::memory_order_acquire) || bWriteInFlight ||
        writeQueue.empty())
    {
        return;
    }

    bWriteInFlight = true;
    const auto pActiveBuf =
        std::make_shared<std::vector<uint8_t>>(std::move(writeQueue.front()));
    writeQueue.pop_front();

    asio::async_write(clientSocket, asio::buffer(*pActiveBuf),
                      [this, pActiveBuf](const asio::error_code &ec,
                                         size_t /*bytesTransferred*/)
                      {
                          bWriteInFlight = false;
                          decrementPendingWrite();

                          if (bStopping.load(std::memory_order_acquire))
                          {
                              return;
                          }

                          if (ec)
                          {
                              handleClientDisconnect(ec.message());
                              return;
                          }

                          if (pKickWrite != nullptr)
                          {
                              pKickWrite(this);
                          }
                      });
}

void TcpServerTransport::Impl::kickWrite(Impl *pSelf)
{
    pSelf->doWrite();
}

} // namespace vso::server_transport
