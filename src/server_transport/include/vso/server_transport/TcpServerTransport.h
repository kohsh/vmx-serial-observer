/**
 * @file TcpServerTransport.h
 * @ingroup vso_server_transport
 * @brief Single-client TCP server transport mimicking a point-to-point serial
 * link.
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/server_transport/ITransport.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <cstdint>
#include <memory>
#include <string>

namespace vso::server_transport
{

/**
 * @brief Single-client TCP listener transport mimicking a point-to-point serial
 * link.
 *
 * Accepts one active client at a time on bindHost:port (port 0 selects an
 * ephemeral port). When the active client disconnects, notifies
 * `TransportCallbacks::onDisconnected` and continues listening for subsequent
 * client connections.
 */
class TcpServerTransport final : public ITransport
{
  public:
    /**
     * @brief Constructs a TCP server transport bound to @p bindHost and @p
     * port.
     * @param bindHost Local bind IPv4/IPv6 address (e.g. `"127.0.0.1"`).
     * @param port     TCP listen port, or `0` to let the OS assign an ephemeral
     *                 port.
     */
    TcpServerTransport(std::string bindHost, uint16_t port);
    ~TcpServerTransport() override;

    TcpServerTransport(const TcpServerTransport &)            = delete;
    TcpServerTransport &operator=(const TcpServerTransport &) = delete;

    void               setCallbacks(TransportCallbacks callbacks) override;
    bool               start() override;
    void               stop() override;
    bool               send(std::span<const uint8_t> data) override;
    void               flush(std::chrono::milliseconds timeout =
                                 std::chrono::milliseconds(150)) override;
    [[nodiscard]] bool isConnected() const override;
    [[nodiscard]] std::string endpointDescription() const override;

    /**
     * @brief Returns the bound TCP port (useful when constructed with port 0).
     */
    [[nodiscard]] uint16_t boundPort() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace vso::server_transport
