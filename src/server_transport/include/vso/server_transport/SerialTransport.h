/**
 * @file SerialTransport.h
 * @ingroup vso_server_transport
 * @brief Cross-platform serial/UART and virtual PTY transport backed by Standalone Asio.
 */
#pragma once

#include <vso/server_transport/ITransport.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace vso::server_transport
{

/** @brief Configuration options for SerialTransport. */
struct SerialConfig
{
    std::string               port;                                               /**< Device path (`COM3`, `/dev/cu.usbmodem*`, `/dev/ttys*`), or empty / `"auto"` when `portResolver` is set. */
    uint32_t                  baudRate          = 115200u;                        /**< Serial baud rate in bps (ignored gracefully on USB CDC / POSIX PTYs). */
    bool                      autoReconnect     = true;                           /**< Reopen port automatically if missing or unplugged. */
    std::chrono::milliseconds reconnectInterval = std::chrono::milliseconds(500); /**< Delay between reopen attempts when `SerialConfig::autoReconnect` is true. */
    std::function<std::optional<std::string>()> portResolver;                     /**< Optional dynamic port resolver invoked before each open (supports USB-C hot-plug auto-detection). */
};

/**
 * @brief Cross-platform (Windows & macOS) serial/UART transport backed by Standalone Asio.
 *
 * Supports real serial ports (`COM*`, `/dev/cu.*`) as well as macOS virtual PTYs (`/dev/ttys*`).
 * Automatically retries opening the port on startup failure or physical unplug when
 * `SerialConfig::autoReconnect` is enabled.
 */
class SerialTransport final : public ITransport
{
public:
    /** @brief Constructs a serial transport with the given port and reconnect configuration. */
    explicit SerialTransport(SerialConfig config);
    ~SerialTransport() override;

    SerialTransport(const SerialTransport &)            = delete;
    SerialTransport &operator=(const SerialTransport &) = delete;

    void setCallbacks(TransportCallbacks callbacks) override;
    bool start() override;
    void stop() override;
    bool send(std::span<const uint8_t> data) override;
    void flush(std::chrono::milliseconds timeout = std::chrono::milliseconds(150)) override;
    bool isConnected() const override;
    std::string endpointDescription() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace vso::server_transport
