/**
 * @file SerialPortWatcher.h
 * @ingroup vmxdeck_server_transport
 * @brief Reports VMX Deck serial ports as they are plugged in and unplugged.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_transport/SerialDiscovery.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vmxdeck::server_transport
{

/** @brief What a `SerialPortWatcher` watches for, and how often. */
struct SerialPortWatcherConfig
{
    /** @brief Ports scoring above 0 against these (see `scoreSerialPort()`)
     *         are reported; ignored when `fixedPort` is set. */
    SerialMatchCriteria criteria;
    /** @brief One port to report as present from `start()` to `stop()`
     *         (a PTY, or a port that does not identify itself);
     *         `SerialTransport`'s reconnect loop waits for it to open. */
    std::string fixedPort;
    /** @brief How often the port list is re-read. */
    std::chrono::milliseconds pollInterval = std::chrono::milliseconds(500);
    /** @brief Port lister; empty means `enumerateSerialPorts()`. Tests
     *         replace it to simulate plugging and unplugging. */
    std::function<std::vector<SerialPortInfo>()> enumerator;
};

/**
 * @brief Watches for matching serial ports and reports each one as it
 *        appears and disappears, so a host can serve every VMX Deck device at once.
 *
 * Ports are told apart by their OS path (`SerialPortInfo::port`). The host
 * typically opens a `SerialTransport` pinned to each added port and stops it
 * when the port is removed.
 *
 * Callbacks run on the watcher's thread (and on the caller's thread for the
 * first poll inside `start()`), with no lock held. They must not call
 * `stop()` or destroy the watcher.
 */
class SerialPortWatcher
{
  public:
    /** @brief Receives one port. */
    using PortFn = std::function<void(const SerialPortInfo &)>;

    /** @brief The watcher's two reports. */
    struct Callbacks
    {
        PortFn onPortAdded;   /**< A matching port appeared. */
        PortFn onPortRemoved; /**< A reported port disappeared. */
    };

    explicit SerialPortWatcher(SerialPortWatcherConfig config);
    ~SerialPortWatcher();

    SerialPortWatcher(const SerialPortWatcher &)            = delete;
    SerialPortWatcher &operator=(const SerialPortWatcher &) = delete;
    SerialPortWatcher(SerialPortWatcher &&)                 = delete;
    SerialPortWatcher &operator=(SerialPortWatcher &&)      = delete;

    /** @brief Sets the callbacks (set before `start()`). */
    void setCallbacks(Callbacks callbacks);

    /**
     * @brief Reports the ports present now, then keeps polling on a thread.
     *        Does nothing if already running.
     */
    void start();

    /**
     * @brief Stops polling and forgets the ports, without reporting them as
     *        removed (the caller is tearing down). `start()` may follow.
     */
    void stop();

    /** @brief True between `start()` and `stop()`. */
    [[nodiscard]] bool isRunning() const;

    /** @brief The ports currently reported as present, sorted by path. */
    [[nodiscard]] std::vector<SerialPortInfo> ports() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace vmxdeck::server_transport
