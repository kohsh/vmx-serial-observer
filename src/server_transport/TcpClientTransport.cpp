/**
 * @file TcpClientTransport.cpp
 * @brief Standalone Asio TCP client transport with auto-reconnect and manual
 * drop/reconnect.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/server_transport/TcpClientTransport.h>

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <asio.hpp>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <array>
#include <atomic>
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

struct TcpClientTransport::Impl
{
    std::string               host;
    uint16_t                  port           = 0U;
    bool                      bAutoReconnect = false;
    std::chrono::milliseconds reconnectInterval =
        std::chrono::milliseconds(500);

    asio::io_context io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>>
                                         workGuard;
    asio::ip::tcp::resolver              resolver{io};
    asio::ip::tcp::socket                socket{io};
    asio::steady_timer                   reconnectTimer{io};
    std::array<uint8_t, kReadBufferSize> readBuf{};
    std::deque<std::vector<uint8_t>>     writeQueue;
    bool                                 bWriteInFlight = false;
    bool                                 bManualPause   = false;

    std::atomic<bool> bRunning{false};
    std::atomic<bool> bStopping{false};
    std::atomic<bool> bConnected{false};

    using WriteKickFn = void (*)(Impl *);

    mutable std::mutex cbMutex;
    TransportCallbacks callbacks;
    std::thread        ioThread;
    WriteKickFn        pKickWrite = &Impl::kickWrite;

    Impl(std::string h, uint16_t p, bool bReconnect,
         std::chrono::milliseconds interval);

    [[nodiscard]] TransportCallbacks copyCallbacks() const;
    void                             closeAllOnIoThread();
    void                             scheduleReconnect();
    void handleDisconnect(const std::string &reason, bool bAllowReconnect);
    void onConnectComplete(const asio::error_code &connEc);
    void doConnect();
    void doRead();
    void doWrite();
    static void kickWrite(Impl *pSelf);
};

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

TcpClientTransport::TcpClientTransport(
    std::string host, uint16_t port, bool bAutoReconnect,
    std::chrono::milliseconds reconnectInterval)
    : m_pImpl(std::make_unique<Impl>(std::move(host), port, bAutoReconnect,
                                     reconnectInterval))
{
}

TcpClientTransport::~TcpClientTransport()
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

void TcpClientTransport::setCallbacks(TransportCallbacks callbacks)
{
    const std::scoped_lock lock(m_pImpl->cbMutex);
    m_pImpl->callbacks = std::move(callbacks);
}

bool TcpClientTransport::start()
{
    if (m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        return true;
    }

    m_pImpl->io.restart();
    m_pImpl->workGuard.emplace(asio::make_work_guard(m_pImpl->io));
    m_pImpl->bStopping.store(false, std::memory_order_release);
    m_pImpl->bManualPause = false;
    m_pImpl->bRunning.store(true, std::memory_order_release);

    asio::post(m_pImpl->io, [this] { m_pImpl->doConnect(); });
    m_pImpl->ioThread = std::thread([this] { m_pImpl->io.run(); });
    return true;
}

void TcpClientTransport::stop()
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

bool TcpClientTransport::send(std::span<const uint8_t> data)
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

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(m_pImpl->io,
               [this, bytes = std::move(payload)]() mutable
               {
                   if (m_pImpl->bStopping.load(std::memory_order_acquire) ||
                       !m_pImpl->bConnected.load(std::memory_order_acquire))
                   {
                       return;
                   }
                   if (m_pImpl->writeQueue.size() >= kMaxQueuedWrites)
                   {
                       return;
                   }
                   m_pImpl->writeQueue.push_back(std::move(bytes));
                   m_pImpl->doWrite();
               });

    return true;
}

bool TcpClientTransport::isConnected() const
{
    return m_pImpl->bConnected.load(std::memory_order_acquire);
}

std::string TcpClientTransport::endpointDescription() const
{
    return "tcp://" + m_pImpl->host + ":" + std::to_string(m_pImpl->port);
}

void TcpClientTransport::disconnect()
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        return;
    }

    asio::post(m_pImpl->io,
               [this]
               {
                   m_pImpl->bManualPause = true;
                   m_pImpl->resolver.cancel();
                   m_pImpl->reconnectTimer.cancel();
                   m_pImpl->handleDisconnect("manual disconnect", false);
               });
}

void TcpClientTransport::reconnect()
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        return;
    }

    asio::post(m_pImpl->io,
               [this]
               {
                   m_pImpl->bManualPause = false;
                   m_pImpl->reconnectTimer.cancel();
                   if (m_pImpl->bConnected.load(std::memory_order_acquire))
                   {
                       m_pImpl->handleDisconnect("reconnecting", false);
                   }
                   m_pImpl->doConnect();
               });
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

TcpClientTransport::Impl::Impl(std::string h, uint16_t p, bool bReconnect,
                               std::chrono::milliseconds interval)
    : host(std::move(h)), port(p), bAutoReconnect(bReconnect),
      reconnectInterval(interval)
{
}

TransportCallbacks TcpClientTransport::Impl::copyCallbacks() const
{
    const std::scoped_lock lock(cbMutex);
    return callbacks;
}

void TcpClientTransport::Impl::closeAllOnIoThread()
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
    bWriteInFlight = false;
    bConnected.store(false, std::memory_order_release);
    workGuard.reset();
}

void TcpClientTransport::Impl::scheduleReconnect()
{
    if (bStopping.load(std::memory_order_acquire) || !bAutoReconnect ||
        bManualPause)
    {
        return;
    }

    reconnectTimer.expires_after(reconnectInterval);
    reconnectTimer.async_wait(
        [this](const asio::error_code &ec)
        {
            if (ec || bStopping.load(std::memory_order_acquire) || bManualPause)
            {
                return;
            }
            doConnect();
        });
}

void TcpClientTransport::Impl::handleDisconnect(const std::string &reason,
                                                bool bAllowReconnect)
{
    const bool bWasConnected =
        bConnected.exchange(false, std::memory_order_acq_rel);

    asio::error_code ec;
    if (socket.is_open())
    {
        socket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
        socket.close(ec);
    }

    writeQueue.clear();
    bWriteInFlight = false;

    if (bWasConnected && !bStopping.load(std::memory_order_acquire))
    {
        const auto cb = copyCallbacks();
        if (cb.onDisconnected)
        {
            cb.onDisconnected(reason);
        }
    }

    if (bAllowReconnect)
    {
        scheduleReconnect();
    }
}

void TcpClientTransport::Impl::onConnectComplete(const asio::error_code &connEc)
{
    if (bStopping.load(std::memory_order_acquire) || bManualPause)
    {
        asio::error_code closeEc;
        socket.close(closeEc);
        return;
    }

    if (connEc)
    {
        asio::error_code closeEc;
        socket.close(closeEc);
        if (bAutoReconnect)
        {
            scheduleReconnect();
        }
        else
        {
            const auto cb = copyCallbacks();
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

void TcpClientTransport::Impl::doConnect()
{
    if (bStopping.load(std::memory_order_acquire) ||
        bConnected.load(std::memory_order_acquire))
    {
        return;
    }

    // Fast path for IP literals (e.g. "127.0.0.1", "::1") — avoids DNS/mDNS
    // lookup and calls socket.async_connect directly without building an
    // endpoint vector.
    asio::error_code addrEc;
    const auto       addr = asio::ip::make_address(host, addrEc);
    if (!addrEc)
    {
        const asio::ip::tcp::endpoint ep(addr, port);
        socket.async_connect(ep, [this](const asio::error_code &connEc)
                             { onConnectComplete(connEc); });
        return;
    }

    resolver.async_resolve(
        host, std::to_string(port),
        [this](const asio::error_code                      &ec,
               const asio::ip::tcp::resolver::results_type &results)
        {
            if (bStopping.load(std::memory_order_acquire) || bManualPause)
            {
                return;
            }

            if (ec)
            {
                scheduleReconnect();
                return;
            }

            asio::async_connect(socket, results,
                                [this](const asio::error_code &connEc,
                                       const asio::ip::tcp::endpoint & /*ep*/)
                                { onConnectComplete(connEc); });
        });
}

void TcpClientTransport::Impl::doRead()
{
    if (bStopping.load(std::memory_order_acquire) ||
        !bConnected.load(std::memory_order_acquire))
    {
        return;
    }

    socket.async_read_some(
        asio::buffer(readBuf),
        [this](const asio::error_code &ec, size_t bytesTransferred)
        {
            if (bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (ec)
            {
                handleDisconnect(ec == asio::error::eof ? "server disconnected"
                                                        : ec.message(),
                                 !bManualPause);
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

void TcpClientTransport::Impl::doWrite()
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

    asio::async_write(socket, asio::buffer(*pActiveBuf),
                      [this, pActiveBuf](const asio::error_code &ec,
                                         size_t /*bytesTransferred*/)
                      {
                          bWriteInFlight = false;

                          if (bStopping.load(std::memory_order_acquire))
                          {
                              return;
                          }

                          if (ec)
                          {
                              handleDisconnect(ec.message(), !bManualPause);
                              return;
                          }

                          if (pKickWrite != nullptr)
                          {
                              pKickWrite(this);
                          }
                      });
}

void TcpClientTransport::Impl::kickWrite(Impl *pSelf)
{
    pSelf->doWrite();
}

} // namespace vso::server_transport
