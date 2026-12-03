#pragma once

#include <vso/transport/ITransport.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace vso::transport
{

struct SerialConfig
{
    std::string               port;
    uint32_t                  baudRate          = 115200u;
    bool                      autoReconnect     = true;
    std::chrono::milliseconds reconnectInterval = std::chrono::milliseconds(500);
};

/**
 * @brief Cross-platform (Windows & macOS) serial/UART transport backed by Standalone Asio.
 *
 * Supports real serial ports (COM*, /dev/cu.*) as well as macOS virtual PTYs (/dev/ttys*).
 * Automatically retries opening the port on startup failure or physical unplug when
 * autoReconnect is enabled.
 */
class SerialTransport final : public ITransport
{
public:
    explicit SerialTransport(SerialConfig config);
    ~SerialTransport() override;

    SerialTransport(const SerialTransport &)            = delete;
    SerialTransport &operator=(const SerialTransport &) = delete;

    void setCallbacks(TransportCallbacks callbacks) override;
    bool start() override;
    void stop() override;
    bool send(std::span<const uint8_t> data) override;
    bool isConnected() const override;
    std::string endpointDescription() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace vso::transport
