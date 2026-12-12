/**
 * @file WebSocketTransport.h
 * @ingroup vmxdeck_web_service
 * @brief One WebSocket connection as an `ITransport` (private).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace crow::websocket
{
struct connection;
} // namespace crow::websocket

namespace vmxdeck::web_service
{

/**
 * @brief A WebSocket connection, carrying the wire byte stream.
 *
 * `WebListener` creates one per connection and forwards Crow's events to
 * it (`onBinary()`, `onClosed()`), on that connection's I/O thread. Bytes
 * that arrive before `start()` are kept and delivered by it. No callback
 * runs after `stop()` returns, and `onDisconnected` is reported once.
 */
class WebSocketTransport final : public vmxdeck::server_transport::ITransport
{
  public:
    WebSocketTransport(
        crow::websocket::connection *pConnection,
        std::string                  description
    );
    ~WebSocketTransport() override;

    WebSocketTransport(const WebSocketTransport &)            = delete;
    WebSocketTransport &operator=(const WebSocketTransport &) = delete;
    WebSocketTransport(WebSocketTransport &&)                 = delete;
    WebSocketTransport &operator=(WebSocketTransport &&)      = delete;

    // ---- ITransport ----
    void setCallbacks(
        vmxdeck::server_transport::TransportCallbacks callbacks
    ) override;
    bool                      start() override;
    void                      stop() override;
    bool                      send(std::span<const uint8_t> data) override;
    [[nodiscard]] bool        isConnected() const override;
    [[nodiscard]] std::string endpointDescription() const override;

    // ---- From WebListener (on the connection's I/O thread) ----

    /** @brief A binary message arrived. */
    void onBinary(const std::string &data);
    /** @brief Crow closed the connection; it is gone after this returns. */
    void onClosed(const std::string &reason);

    /** @brief Closes the connection, reporting @p reason. */
    void disconnect(const std::string &reason);
    /** @brief True once closed or stopped. */
    [[nodiscard]] bool isClosed() const;

  private:
    /** @brief Reports a disconnect once, unless stopped. */
    void reportDisconnect(const std::string &reason);

    const std::string m_description;

    /** Guards m_pConnection: Crow frees the connection after onClosed().
        Recursive: on the connection's own thread, Crow's close() can run
        the close handler (and so onClosed()) inline. */
    mutable std::recursive_mutex m_connectionMutex;
    crow::websocket::connection *m_pConnection;

    /** Held while a callback runs, so stop() waits for it (recursive:
        a callback may stop or disconnect its own transport). */
    std::recursive_mutex                          m_gateMutex;
    vmxdeck::server_transport::TransportCallbacks m_callbacks;
    std::vector<uint8_t> m_early; /**< Bytes before start(). */
    bool                 m_bStarted  = false;
    bool                 m_bStopped  = false;
    bool                 m_bReported = false;

    std::atomic<bool> m_bClosed{false};
};

} // namespace vmxdeck::web_service
