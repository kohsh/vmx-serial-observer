/**
 * @file ClientHost.h
 * @brief Serves wire clients (VMX Deck devices over serial, clients over TCP,
 *        browsers over WebSocket) from one shared mixer, and reports each
 *        source's and client's status.
 *
 * @defgroup vmxdeck_host_service Client Host (C++20)
 * @brief `vmxdeck::host_service::ClientHost`: the client side of the host apps and
 *        the CLI. Runs the serial, TCP and web sources, gives every client its own
 *        `vmxdeck::server::VmxBridge` and `vmxdeck::server::ServerSession` on the
 *        shared `vmxdeck::mixer_host::MixerHost`, and exposes a status model.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/host_service/ClientHostTypes.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

namespace vmxdeck::mixer_host
{
class MixerHost;
} // namespace vmxdeck::mixer_host

namespace vmxdeck::host_service
{

/**
 * @brief The USB strings a VMX Deck device reports (from `usb_identity.h`), for
 *        matching its serial port.
 */
vmxdeck::server_transport::SerialMatchCriteria vmxDeckDeviceCriteria();

/**
 * @brief Runs the enabled client sources and one wire session per client.
 *
 * - **Serial:** every port identifying itself as a VMX Deck device gets a client,
 *   added when plugged in and removed when unplugged; a fixed port gets one
 *   client that waits for the port to open.
 * - **TCP:** a `vmxdeck::server_transport::TcpListener` gives every accepted
 *   client its own session; the client is removed when it leaves.
 * - **Web:** a `vmxdeck::web_service::WebListener` serves the mixer page, and
 *   every WebSocket on `/ws` is a client like a TCP one.
 *
 * Sources switch on and off at run time (`setSerialSource()`,
 * `setTcpSource()`, `setWebSource()`); turning one off disconnects only its own clients.
 *
 * Status is read like `vmxdeck::local_mixer::LocalMixerObserver`'s model:
 * `snapshot()`, `takeEvents()` and an optional wake callback.
 *
 * All sources and clients are created and destroyed on the host's own worker
 * thread. The public functions are thread-safe; they must not be called from
 * the wake or log callbacks, except `snapshot()` and `takeEvents()`.
 */
class ClientHost
{
  public:
    /** @brief Most undrained events kept before they collapse into one
     *         `ClientHostEventKind::Resync`. */
    static constexpr size_t kMaxQueuedEvents = 1024U;

    /**
     * @brief Creates a stopped host.
     * @throws std::invalid_argument if @p pMixerHost is null.
     */
    ClientHost(
        std::shared_ptr<vmxdeck::mixer_host::MixerHost> pMixerHost,
        ClientHostConfig                                config
    );
    ~ClientHost();

    ClientHost(const ClientHost &)            = delete;
    ClientHost &operator=(const ClientHost &) = delete;
    ClientHost(ClientHost &&)                 = delete;
    ClientHost &operator=(ClientHost &&)      = delete;

    /**
     * @brief Starts the enabled sources.
     * @return False if an enabled source failed to start (the TCP or web
     *         port could not be bound); the others still run.
     */
    bool start();

    /** @brief Stops every source and disconnects every client. */
    void stop();

    /** @brief True between `start()` and `stop()`. */
    [[nodiscard]] bool isRunning() const;

    /**
     * @brief Replaces the serial source's settings, restarting it (and
     *        dropping its clients) if the host is running.
     */
    void setSerialSource(SerialSourceConfig config);

    /**
     * @brief Replaces the TCP source's settings, restarting it (and dropping
     *        its clients) if the host is running.
     * @return False if the source is enabled, the host runs, and listening
     *         failed.
     */
    bool setTcpSource(TcpSourceConfig config);

    /**
     * @brief Replaces the web source's settings, restarting it (and dropping
     *        its clients) if the host is running.
     * @return False if the source is enabled, the host runs, and listening
     *         failed.
     */
    bool setWebSource(WebSourceConfig config);

    /** @brief Current sources and clients, with live session counters. */
    [[nodiscard]] ClientHostSnapshot snapshot() const;

    /** @brief Changes since the last call, oldest first. */
    std::vector<ClientHostEvent> takeEvents();

    /**
     * @brief Sets (or clears) the callback that says events are queued.
     *        It fires once per batch, until `takeEvents()` drains it.
     */
    void setWakeCallback(std::function<void()> callback);

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace vmxdeck::host_service

/** @} */
