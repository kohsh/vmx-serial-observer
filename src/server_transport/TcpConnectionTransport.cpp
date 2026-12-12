/**
 * @file TcpConnectionTransport.cpp
 * @ingroup vmxdeck_server_transport
 * @brief One accepted TCP client, handed out by
 *        `vmxdeck::server_transport::TcpListener`.
 */

/* ==== Application Includes ================================================ */
#include "TcpConnectionTransport.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::server_transport
{

/* ==== Public Function Implementations ===================================== */

TcpConnectionTransport::TcpConnectionTransport()
{
    m_session.setLinkLostHandler(
        [this](const std::string &reason)
        {
            m_bClosed.store(true, std::memory_order_release);
            (void)m_session.closeConnection(reason);
        }
    );
}

TcpConnectionTransport::~TcpConnectionTransport()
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

asio::io_context &
TcpConnectionTransport::io()
{
    return m_session.io();
}

void
TcpConnectionTransport::adoptSocket
(
    asio::ip::tcp::socket socket
)
{
    asio::error_code ec;
    const auto       peer = socket.remote_endpoint(ec);
    if (!ec)
    {
        m_description = "tcp://" + peer.address().to_string() + ":" +
                        std::to_string(peer.port());
    }
    m_session.socket() = std::move(socket);
}

void
TcpConnectionTransport::setCallbacks
(
    TransportCallbacks callbacks
)
{
    m_session.setCallbacks(std::move(callbacks));
}

bool
TcpConnectionTransport::start()
{
    const std::scoped_lock lock(m_mutex);
    if (m_bStarted || m_bClosed.load(std::memory_order_acquire))
    {
        return m_bStarted && !m_bClosed.load(std::memory_order_acquire);
    }
    m_bStarted = true;
    m_session.prepareStart();
    m_session.launchIoThread();
    // Report the connection and start reading on the connection's own thread.
    asio::post(
        m_session.io(),
        [this]
        {
            if (!m_session.isStopping())
            {
                m_session.attachConnectedSocket();
            }
        }
    );
    return true;
}

void
TcpConnectionTransport::stop()
{
    m_bClosed.store(true, std::memory_order_release);
    bool bStarted = false;
    {
        const std::scoped_lock lock(m_mutex);
        bStarted = m_bStarted;
    }
    if (bStarted)
    {
        m_session.stop([] {});
        return;
    }
    asio::error_code ec;
    if (m_session.socket().is_open())
    {
        m_session.socket().close(ec);
    }
}

bool
TcpConnectionTransport::send
(
    std::span<const uint8_t> data
)
{
    return m_session.send(data);
}

void
TcpConnectionTransport::flush
(
    std::chrono::milliseconds timeout
)
{
    m_session.flush(timeout);
}

bool
TcpConnectionTransport::isConnected() const
{
    return m_session.isConnected();
}

std::string
TcpConnectionTransport::endpointDescription() const
{
    return m_description;
}

void
TcpConnectionTransport::disconnect
(
    const std::string &reason
)
{
    m_bClosed.store(true, std::memory_order_release);
    bool bStarted = false;
    {
        const std::scoped_lock lock(m_mutex);
        bStarted = m_bStarted;
    }
    if (bStarted && m_session.isRunning())
    {
        // The socket belongs to the connection's I/O thread.
        asio::post(
            m_session.io(),
            // NOLINTNEXTLINE(bugprone-exception-escape): an asio handler like the rest
            [this, reason] { (void)m_session.closeConnection(reason); }
        );
        return;
    }
    asio::error_code ec;
    if (!bStarted && m_session.socket().is_open())
    {
        m_session.socket().close(ec);
    }
}

bool
TcpConnectionTransport::isClosed() const
{
    return m_bClosed.load(std::memory_order_acquire);
}

} // namespace vmxdeck::server_transport
