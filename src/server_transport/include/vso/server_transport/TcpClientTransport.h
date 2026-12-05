/**
 * @file TcpClientTransport.h
 * @ingroup vso_server_transport
 * @brief TCP client transport with optional auto-reconnect and interactive drop/reconnect.
 */
#pragma once

#include <vso/server_transport/ITransport.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace vso::server_transport
{

/**
 * @brief TCP client transport for connecting server_test_client to the host server.
 *
 * Supports optional automatic reconnection and explicit disconnect()/reconnect()
 * controls for interactive testing.
 */
class TcpClientTransport final : public ITransport
{
public:
    /**
     * @brief Constructs a TCP client targeting @p host and @p port.
     * @param host              Target IP address or hostname.
     * @param port              Target TCP port.
     * @param autoReconnect     When true, retries connecting on failure or peer disconnect.
     * @param reconnectInterval Delay between automatic reconnect attempts.
     */
    TcpClientTransport(
        std::string               host,
        uint16_t                  port,
        bool                      autoReconnect     = false,
        std::chrono::milliseconds reconnectInterval = std::chrono::milliseconds(500));
    ~TcpClientTransport() override;

    TcpClientTransport(const TcpClientTransport &)            = delete;
    TcpClientTransport &operator=(const TcpClientTransport &) = delete;

    void setCallbacks(TransportCallbacks callbacks) override;
    bool start() override;
    void stop() override;
    bool send(std::span<const uint8_t> data) override;
    bool isConnected() const override;
    std::string endpointDescription() const override;

    /**
     * @brief Drops the current connection without stopping the transport thread.
     */
    void disconnect();

    /**
     * @brief Initiates a fresh connection attempt (drops any existing connection first).
     */
    void reconnect();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace vso::server_transport
