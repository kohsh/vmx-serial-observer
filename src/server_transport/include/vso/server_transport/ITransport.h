/**
 * @file ITransport.h
 * @brief Platform- and bus-agnostic asynchronous byte-stream transport
 * interface.
 *
 * @defgroup vso_server_transport Server Transport Layer (C++20)
 * @brief Standalone Asio TCP, serial/PTY, and in-memory byte transports behind
 * `vso::server_transport::ITransport`.
 * @{
 */
#pragma once

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace vso::server_transport
{

/**
 * @brief Event callbacks invoked by an `ITransport` implementation.
 *
 * Callbacks are invoked serially on the transport's internal I/O context
 * (or caller thread for `InMemoryTransport`). Callbacks may safely invoke
 * `ITransport::send()`, `ITransport::isConnected()`, or `ITransport::stop()`.
 */
struct TransportCallbacks
{
    std::function<void()> onConnected; /**< Invoked when a peer link becomes
                                            active. */
    std::function<void(const std::string &reason)>
        onDisconnected; /**< Invoked when an active link drops, with a
                           human-readable reason. */
    std::function<void(std::span<const uint8_t> data)>
        onBytesReceived; /**< Invoked with each incoming raw byte chunk (valid
                            during callback). */
};

/**
 * @brief Platform- and bus-agnostic byte-stream transport abstraction.
 *
 * Hides concrete TCP, serial/UART, or in-memory test pipes behind a uniform
 * async byte-stream API.
 */
class ITransport
{
  public:
    virtual ~ITransport() = default;

    /**
     * @brief Registers lifecycle and receive callbacks.
     * @param callbacks Callback bundle (replaces any previously registered
     * handlers).
     */
    virtual void setCallbacks(TransportCallbacks callbacks) = 0;

    /**
     * @brief Starts the transport (binds socket, initiates connection, or opens
     * serial port).
     *
     * @return true if started successfully, false on unrecoverable startup
     * failure.
     */
    virtual bool start() = 0;

    /**
     * @brief Stops the transport, cancels pending I/O, and joins internal
     * threads.
     *
     * Idempotent. After stop() returns from an external thread, no further
     * callbacks will fire.
     */
    virtual void stop() = 0;

    /**
     * @brief Queues raw bytes for transmission to the peer. Thread-safe.
     *
     * @param data Raw bytes to copy into the outbound queue.
     * @return true if accepted for transmission, false if not connected or
     * queue full.
     */
    virtual bool send(std::span<const uint8_t> data) = 0;

    /**
     * @brief Waits briefly for queued outbound writes to be handed to the OS
     * transport.
     *
     * Used during orderly shutdown (e.g. flushing `VSO_MSG_SERVER_GOODBYE`
     * before closing). Never blocks longer than @p timeout. Default
     * implementation is a no-op.
     */
    virtual void
    flush(std::chrono::milliseconds timeout = std::chrono::milliseconds(150))
    {
        (void)timeout;
    }

    /**
     * @brief Returns true if a peer link is currently active. Thread-safe.
     * @return Current connection state.
     */
    [[nodiscard]] virtual bool isConnected() const = 0;

    /**
     * @brief Human-readable endpoint string for diagnostics/UI (e.g.
     * `"tcp://127.0.0.1:9000"`).
     * @return Endpoint descriptor string.
     */
    [[nodiscard]] virtual std::string endpointDescription() const = 0;
};

} // namespace vso::server_transport

/** @} */ /* end of vso_server_transport */
