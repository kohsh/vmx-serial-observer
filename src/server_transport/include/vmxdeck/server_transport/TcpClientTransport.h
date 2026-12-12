/**
 * @file TcpClientTransport.h
 * @ingroup vmxdeck_server_transport
 * @brief TCP client transport with optional auto-reconnect and interactive
 * drop/reconnect.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace vmxdeck::server_transport
{

/**
 * @brief TCP client transport for connecting server_test_client to the host
 * server.
 *
 * Supports optional automatic reconnection and explicit
 * disconnect()/reconnect() controls for interactive testing.
 *
 * This is the *dialing* side of a TCP link (e.g. `server_test_client`, or
 * connecting to a Renode socket bridge). `TcpServerTransport` is the
 * *listening* side. Once connected, both share the same internal stream
 * engine, so data flow, disconnect reporting and shutdown behave
 * identically.
 */
class TcpClientTransport final : public ITransport
{
  public:
    /**
     * @brief Constructs a TCP client targeting @p host and @p port.
     * @param host              Target IP address or hostname.
     * @param port              Target TCP port.
     * @param bAutoReconnect    When true, retries connecting on failure or peer
     *                          disconnect.
     * @param reconnectInterval Delay between automatic reconnect attempts.
     */
    TcpClientTransport(
        std::string               host,
        uint16_t                  port,
        bool                      bAutoReconnect = false,
        std::chrono::milliseconds reconnectInterval =
            std::chrono::milliseconds(500)
    );
    ~TcpClientTransport() override;

    TcpClientTransport(const TcpClientTransport &)            = delete;
    TcpClientTransport &operator=(const TcpClientTransport &) = delete;

    void               setCallbacks(TransportCallbacks callbacks) override;
    bool               start() override;
    void               stop() override;
    bool               send(std::span<const uint8_t> data) override;
    [[nodiscard]] bool isConnected() const override;
    [[nodiscard]] std::string endpointDescription() const override;

    /**
     * @brief Drops the current connection without stopping the transport
     * thread.
     */
    void disconnect();

    /**
     * @brief Initiates a fresh connection attempt (drops any existing
     * connection first).
     */
    void reconnect();

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace vmxdeck::server_transport
