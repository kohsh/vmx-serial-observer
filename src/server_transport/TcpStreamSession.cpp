/**
 * @file TcpStreamSession.cpp
 * @brief Connected-socket engine shared by the TCP server and client
 *        transports.
 */

/* ==== Application Includes ================================================ */
#include "TcpStreamSession.h"

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Public Function Implementations ===================================== */

TcpStreamSession::TcpStreamSession
(
    std::string eofReason
)
: m_eofReason(std::move(eofReason))
{
}

asio::io_context &
TcpStreamSession::io()
{
    return m_io;
}

asio::ip::tcp::socket &
TcpStreamSession::socket()
{
    return m_socket;
}

void
TcpStreamSession::setCallbacks
(
    TransportCallbacks callbacks
)
{
    const std::scoped_lock lock(m_cbMutex);
    m_callbacks = std::move(callbacks);
}

TransportCallbacks
TcpStreamSession::copyCallbacks() const
{
    const std::scoped_lock lock(m_cbMutex);
    return m_callbacks;
}

void
TcpStreamSession::setLinkLostHandler
(
    LinkLostFn handler
)
{
    m_onLinkLost = std::move(handler);
}

void
TcpStreamSession::prepareStart()
{
    m_io.restart();
    m_workGuard.emplace(asio::make_work_guard(m_io));
    m_bStopping.store(false, std::memory_order_release);
}

void
TcpStreamSession::launchIoThread()
{
    m_bRunning.store(true, std::memory_order_release);
    m_ioThread = std::thread([this] { m_io.run(); });
}

void
TcpStreamSession::stop
(
    const std::function<void()> &cancelRole
)
{
    const bool bOnIoThread =
        m_ioThread.joinable() &&
        (std::this_thread::get_id() == m_ioThread.get_id());

    if (!m_bRunning.load(std::memory_order_acquire))
    {
        if (m_ioThread.joinable() && !bOnIoThread)
        {
            m_ioThread.join();
        }
        return;
    }

    m_bStopping.store(true, std::memory_order_release);

    if (bOnIoThread)
    {
        cancelRole();
        closeAllOnIoThread();
        m_bRunning.store(false, std::memory_order_release);
        return;
    }

    asio::post(
        m_io,
        [this, cancelRole]
        {
            cancelRole();
            closeAllOnIoThread();
        }
    );

    if (m_ioThread.joinable())
    {
        m_ioThread.join();
    }

    m_bRunning.store(false, std::memory_order_release);
}

bool
TcpStreamSession::send
(
    std::span<const uint8_t> data
)
{
    if (!m_bRunning.load(std::memory_order_acquire) ||
        m_bStopping.load(std::memory_order_acquire) ||
        !m_bConnected.load(std::memory_order_acquire))
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    {
        const std::scoped_lock lock(m_flushMutex);
        m_pendingWrites++;
    }

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(
        m_io,
        [this, bytes = std::move(payload)]() mutable
        {
            if (m_bStopping.load(std::memory_order_acquire) ||
                !m_bConnected.load(std::memory_order_acquire) ||
                (m_writeQueue.size() >= kMaxQueuedWrites))
            {
                decrementPendingWrite();
                return;
            }
            m_writeQueue.push_back(std::move(bytes));
            doWrite();
        }
    );

    return true;
}

void
TcpStreamSession::flush
(
    std::chrono::milliseconds timeout
)
{
    if (!m_bRunning.load(std::memory_order_acquire) ||
        !m_bConnected.load(std::memory_order_acquire))
    {
        return;
    }
    if (m_ioThread.joinable() &&
        (std::this_thread::get_id() == m_ioThread.get_id()))
    {
        return;
    }

    std::unique_lock<std::mutex> lock(m_flushMutex);
    (void)m_flushCv.wait_for(
        lock, timeout,
        [this]
        {
            return (m_pendingWrites == 0U) ||
                   m_bStopping.load(std::memory_order_acquire) ||
                   !m_bConnected.load(std::memory_order_acquire);
        }
    );
}

bool
TcpStreamSession::isRunning() const
{
    return m_bRunning.load(std::memory_order_acquire);
}

bool
TcpStreamSession::isStopping() const
{
    return m_bStopping.load(std::memory_order_acquire);
}

bool
TcpStreamSession::isConnected() const
{
    return m_bConnected.load(std::memory_order_acquire);
}

void
TcpStreamSession::attachConnectedSocket()
{
    asio::error_code optEc;
    m_socket.set_option(asio::ip::tcp::no_delay(true), optEc);

    resetWriteQueue();
    m_bConnected.store(true, std::memory_order_release);

    const auto cb = copyCallbacks();
    if (cb.onConnected)
    {
        cb.onConnected();
    }

    if (!m_bStopping.load(std::memory_order_acquire) &&
        m_bConnected.load(std::memory_order_acquire))
    {
        doRead();
    }
}

bool
TcpStreamSession::closeConnection
(
    const std::string &reason
)
{
    const bool bWasConnected =
        m_bConnected.exchange(false, std::memory_order_acq_rel);

    asio::error_code ec;
    if (m_socket.is_open())
    {
        m_socket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
        m_socket.close(ec);
    }

    resetWriteQueue();
    clearPendingWritesAndNotify();

    if (bWasConnected && !m_bStopping.load(std::memory_order_acquire))
    {
        const auto cb = copyCallbacks();
        if (cb.onDisconnected)
        {
            cb.onDisconnected(reason);
        }
    }
    return bWasConnected;
}

/* ==== Private Function Implementations ==================================== */

void
TcpStreamSession::closeAllOnIoThread()
{
    asio::error_code ec;
    if (m_socket.is_open())
    {
        m_socket.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
        m_socket.close(ec);
    }
    resetWriteQueue();
    m_bConnected.store(false, std::memory_order_release);
    clearPendingWritesAndNotify();
    m_workGuard.reset();
}

void
TcpStreamSession::clearPendingWritesAndNotify()
{
    {
        const std::scoped_lock lock(m_flushMutex);
        m_pendingWrites = 0U;
    }
    m_flushCv.notify_all();
}

void
TcpStreamSession::decrementPendingWrite()
{
    bool bEmpty = false;
    {
        const std::scoped_lock lock(m_flushMutex);
        if (m_pendingWrites > 0U)
        {
            m_pendingWrites--;
        }
        bEmpty = (m_pendingWrites == 0U);
    }
    if (bEmpty)
    {
        m_flushCv.notify_all();
    }
}

void
TcpStreamSession::resetWriteQueue()
{
    m_writeQueue.clear();
    m_bWriteInFlight = false;
}

void
TcpStreamSession::doRead()
{
    if (m_bStopping.load(std::memory_order_acquire) ||
        !m_bConnected.load(std::memory_order_acquire))
    {
        return;
    }

    m_socket.async_read_some(
        asio::buffer(m_readBuf),
        [this](const asio::error_code &ec, size_t bytesTransferred)
        {
            if (m_bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (ec)
            {
                if (m_onLinkLost)
                {
                    m_onLinkLost(
                        ec == asio::error::eof ? m_eofReason : ec.message()
                    );
                }
                return;
            }

            if (bytesTransferred > 0U)
            {
                const auto cb = copyCallbacks();
                if (cb.onBytesReceived)
                {
                    cb.onBytesReceived(
                        std::span<const uint8_t>(
                            m_readBuf.data(), bytesTransferred
                        )
                    );
                }
            }

            doRead();
        }
    );
}

void
TcpStreamSession::doWrite()
{
    if (m_bStopping.load(std::memory_order_acquire) ||
        !m_bConnected.load(std::memory_order_acquire) || m_bWriteInFlight ||
        m_writeQueue.empty())
    {
        return;
    }

    m_bWriteInFlight = true;
    const auto pActiveBuf =
        std::make_shared<std::vector<uint8_t>>(std::move(m_writeQueue.front()));
    m_writeQueue.pop_front();

    asio::async_write(
        m_socket, asio::buffer(*pActiveBuf),
        [this,
         pActiveBuf](const asio::error_code &ec, size_t /*bytesTransferred*/)
        {
            m_bWriteInFlight = false;
            decrementPendingWrite();

            if (m_bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (ec)
            {
                if (m_onLinkLost)
                {
                    m_onLinkLost(ec.message());
                }
                return;
            }

            if (m_pKickWrite != nullptr)
            {
                m_pKickWrite(this);
            }
        }
    );
}

/* ==== Static Function Implementations ===================================== */

void
TcpStreamSession::kickWrite
(
    TcpStreamSession *pSelf
)
{
    pSelf->doWrite();
}

} // namespace vmxdeck::server_transport
