/**
 * @file WebSocketTransport.cpp
 * @ingroup vmxdeck_web_service
 * @brief One WebSocket connection as an `ITransport`.
 */

/* ==== Application Includes ================================================ */
#include "WebSocketTransport.h"

/* ==== Library Includes ==================================================== */
#include <crow/websocket.h>

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::web_service
{

/* ==== Public Function Implementations ===================================== */

WebSocketTransport::WebSocketTransport
(
    crow::websocket::connection *pConnection,
    std::string                  description
)
: m_description(std::move(description)), m_pConnection(pConnection)
{
}

WebSocketTransport::~WebSocketTransport()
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
WebSocketTransport::setCallbacks
(
    vmxdeck::server_transport::TransportCallbacks callbacks
)
{
    const std::scoped_lock lock(m_gateMutex);
    m_callbacks = std::move(callbacks);
}

bool
WebSocketTransport::start()
{
    const std::scoped_lock lock(m_gateMutex);
    if (m_bStarted || m_bStopped || m_bClosed.load())
    {
        return m_bStarted && !m_bStopped && !m_bClosed.load();
    }
    m_bStarted = true;
    if (m_callbacks.onConnected)
    {
        m_callbacks.onConnected();
    }
    if (!m_early.empty() && m_callbacks.onBytesReceived)
    {
        const std::vector<uint8_t> early = std::move(m_early);
        m_early.clear();
        m_callbacks.onBytesReceived(std::span<const uint8_t>(early));
    }
    return true;
}

void
WebSocketTransport::stop()
{
    {
        // Waits for a callback in flight; none starts after this.
        const std::scoped_lock lock(m_gateMutex);
        m_bStopped = true;
    }
    disconnect("transport stopped");
}

bool
WebSocketTransport::send
(
    std::span<const uint8_t> data
)
{
    const std::scoped_lock lock(m_connectionMutex);
    if ((m_pConnection == nullptr) || m_bClosed.load())
    {
        return false;
    }
    // Crow queues the message on the connection's own I/O thread.
    m_pConnection->send_binary(std::string(data.begin(), data.end()));
    return true;
}

bool
WebSocketTransport::isConnected() const
{
    const std::scoped_lock lock(m_connectionMutex);
    return (m_pConnection != nullptr) && !m_bClosed.load();
}

std::string
WebSocketTransport::endpointDescription() const
{
    return m_description;
}

void
WebSocketTransport::onBinary
(
    const std::string &data
)
{
    const std::scoped_lock lock(m_gateMutex);
    if (m_bStopped)
    {
        return;
    }
    const auto *pBytes = reinterpret_cast<const uint8_t *>(data.data());
    if (!m_bStarted)
    {
        m_early.insert(m_early.end(), pBytes, pBytes + data.size());
        return;
    }
    if (m_callbacks.onBytesReceived)
    {
        m_callbacks.onBytesReceived(
            std::span<const uint8_t>(pBytes, data.size())
        );
    }
}

void
WebSocketTransport::onClosed
(
    const std::string &reason
)
{
    {
        const std::scoped_lock lock(m_connectionMutex);
        m_pConnection = nullptr;
    }
    m_bClosed.store(true);
    reportDisconnect(
        reason.empty() ? std::string("client closed the connection") : reason
    );
}

void
WebSocketTransport::disconnect
(
    const std::string &reason
)
{
    if (m_bClosed.exchange(true))
    {
        return;
    }
    {
        const std::scoped_lock lock(m_connectionMutex);
        if (m_pConnection != nullptr)
        {
            m_pConnection->close(reason);
        }
    }
    reportDisconnect(reason);
}

bool
WebSocketTransport::isClosed() const
{
    return m_bClosed.load();
}

/* ==== Private Function Implementations ==================================== */

void
WebSocketTransport::reportDisconnect
(
    const std::string &reason
)
{
    const std::scoped_lock lock(m_gateMutex);
    if (m_bStopped || !m_bStarted || m_bReported)
    {
        return;
    }
    m_bReported = true;
    if (m_callbacks.onDisconnected)
    {
        m_callbacks.onDisconnected(reason);
    }
}

} // namespace vmxdeck::web_service
