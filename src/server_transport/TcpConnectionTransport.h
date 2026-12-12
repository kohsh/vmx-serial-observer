/**
 * @file TcpConnectionTransport.h
 * @ingroup vmxdeck_server_transport
 * @brief One accepted TCP client, handed out by
 *        `vmxdeck::server_transport::TcpListener`.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "TcpStreamSession.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/ITransport.h>

#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>

namespace vmxdeck::server_transport
{

/**
 * @brief Single-use transport for one accepted TCP connection.
 *
 * The listener accepts the client's socket directly onto this transport's own
 * `asio::io_context`, so each connection has its own I/O thread, write queue
 * and flush, exactly like `vmxdeck::server_transport::TcpServerTransport`.
 * `start()` reports `onConnected` and starts reading; once the link drops,
 * `disconnect()` or `stop()` is called, the transport is closed for good.
 */
class TcpConnectionTransport final : public ITransport
{
  public:
    TcpConnectionTransport();
    ~TcpConnectionTransport() override;

    TcpConnectionTransport(const TcpConnectionTransport &)            = delete;
    TcpConnectionTransport &operator=(const TcpConnectionTransport &) = delete;

    /** @brief The context the listener accepts this connection's socket on. */
    asio::io_context &io();

    /** @brief Takes the accepted socket (before `start()`). */
    void adoptSocket(asio::ip::tcp::socket socket);

    void               setCallbacks(TransportCallbacks callbacks) override;
    bool               start() override;
    void               stop() override;
    bool               send(std::span<const uint8_t> data) override;
    void               flush(std::chrono::milliseconds timeout) override;
    [[nodiscard]] bool isConnected() const override;
    [[nodiscard]] std::string endpointDescription() const override;

    /**
     * @brief Closes the connection from the server side, reporting
     *        `onDisconnected(reason)` if it was connected.
     */
    void disconnect(const std::string &reason);

    /** @brief True once the connection has ended (it cannot be restarted). */
    [[nodiscard]] bool isClosed() const;

  private:
    TcpStreamSession   m_session{"client disconnected"};
    std::string        m_description = "tcp://(not connected)";
    mutable std::mutex m_mutex; /**< Guards m_bStarted. */
    bool               m_bStarted = false;
    std::atomic<bool>  m_bClosed{false};
};

} // namespace vmxdeck::server_transport
