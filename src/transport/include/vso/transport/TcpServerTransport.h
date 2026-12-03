#pragma once

#include <vso/transport/ITransport.h>

#include <cstdint>
#include <memory>
#include <string>

namespace vso::transport
{

/**
 * @brief Single-client TCP listener transport mimicking a point-to-point serial link.
 *
 * Accepts one active client at a time on bindHost:port (port 0 selects an ephemeral port).
 * When the active client disconnects, notifies onDisconnected() and continues listening
 * for subsequent client connections.
 */
class TcpServerTransport final : public ITransport
{
public:
    TcpServerTransport(std::string bindHost, uint16_t port);
    ~TcpServerTransport() override;

    TcpServerTransport(const TcpServerTransport &)            = delete;
    TcpServerTransport &operator=(const TcpServerTransport &) = delete;

    void setCallbacks(TransportCallbacks callbacks) override;
    bool start() override;
    void stop() override;
    bool send(std::span<const uint8_t> data) override;
    bool isConnected() const override;
    std::string endpointDescription() const override;

    /**
     * @brief Returns the bound TCP port (useful when constructed with port 0).
     */
    uint16_t boundPort() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace vso::transport
