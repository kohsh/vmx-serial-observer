/**
 * @file ServerSession.h
 * @ingroup vso_server
 * @brief Protocol session state machine linking a `vso::server_transport::ITransport` to `vso::server::VmxBridge`.
 */
#pragma once

#include <vso/wire_protocol/frame.h>
#include <vso/wire_protocol/vmx_serial_if.h>
#include <vso/server/VmxBridge.h>
#include <vso/server_transport/ITransport.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace vso::server
{

/** @brief High-level protocol session state from the server's perspective. */
enum class SessionState
{
    Disconnected, /**< No active handshaked client; peak sampling is paused. */
    Connected,    /**< Client completed `VSO_MSG_CLIENT_HELLO` handshake and receives live deltas/peaks. */
};

/** @brief Tuning and diagnostic callback options for ServerSession. */
struct ServerSessionConfig
{
    std::chrono::milliseconds                 defaultPeakPeriod = std::chrono::milliseconds(125);  /**< Default peak sampling interval when client requests 0. */
    std::chrono::milliseconds                 heartbeatTimeout  = std::chrono::milliseconds(3000); /**< Client inactivity timeout in ms (`0ms` disables timeout). */
    std::chrono::milliseconds                 housekeepingTick  = std::chrono::milliseconds(20);   /**< Internal poll cadence for peak flushing and timeout checks. */
    std::function<void(const std::string &)>  logCallback;                                         /**< Optional sink for live server client-impression log lines. */
};

/** @brief Snapshot of cumulative frame and command telemetry for ServerSession. */
struct ServerSessionStats
{
    uint32_t framesRx        = 0u; /**< Total CRC-verified frames decoded from clients. */
    uint32_t framesTx        = 0u; /**< Total frames transmitted to clients. */
    uint32_t crcErrors       = 0u; /**< Incoming frames rejected for CRC mismatch. */
    uint32_t cobsErrors      = 0u; /**< Incoming frames rejected for invalid COBS encoding. */
    uint32_t snapshotsSent   = 0u; /**< Full device/session snapshots sent. */
    uint32_t commandsHandled = 0u; /**< Client control commands processed. */
};

/**
 * @brief Protocol session state machine connecting a `vso::server_transport::ITransport` to `vso::server::VmxBridge`.
 *
 * Manages `VSO_MSG_CLIENT_HELLO` / `VSO_MSG_SERVER_HELLO` handshake, atomic snapshot resyncs,
 * heartbeat liveness timeouts, periodic `VSO_MSG_PEAK_BATCH` flushing, and client command
 * dispatch with `VSO_MSG_ACK` / `VSO_MSG_NACK` replies. Survives client disconnects and restarts
 * continuously while keeping the underlying `vso::server::VmxBridge` warm.
 */
class ServerSession
{
public:
    /**
     * @brief Constructs a session binding @p transport to @p bridge.
     * @param transport Underlying byte transport (`vso::server_transport::TcpServerTransport`,
     *                  `vso::server_transport::SerialTransport`, or `vso::server_transport::InMemoryTransport`).
     * @param bridge    Shared `vso::server::VmxBridge` managing OS audio observers.
     * @param config    Peak period, heartbeat timeout, and logging configuration.
     */
    ServerSession(
        std::shared_ptr<vso::server_transport::ITransport> transport,
        std::shared_ptr<VmxBridge>                  bridge,
        ServerSessionConfig                         config = {});
    ~ServerSession();

    ServerSession(const ServerSession &)            = delete;
    ServerSession &operator=(const ServerSession &) = delete;

    /**
     * @brief Starts the bridge, transport, and background housekeeping thread.
     * @return true if the transport started successfully, false otherwise.
     */
    bool start();

    /**
     * @brief Stops housekeeping, transport, and bridge cleanly. Idempotent.
     */
    void stop();

    /** @brief Returns the current protocol session state. Thread-safe. */
    SessionState       state() const;

    /** @brief Convenience check equivalent to `state() == SessionState::Connected`. */
    bool               isSessionConnected() const;

    /** @brief Returns the monotonic session epoch incremented on each `VSO_MSG_CLIENT_HELLO`. */
    uint32_t           sessionEpoch() const;

    /** @brief Returns a thread-safe snapshot of cumulative frame and command counters. */
    ServerSessionStats stats() const;

private:
    void onTransportConnected();
    void onTransportDisconnected(const std::string &reason);
    void onTransportBytes(std::span<const uint8_t> data);
    void onFrameDecoded(const uint8_t *packet, size_t packetLen);
    void onBridgeEvent(const vso_message_t &msg);

    void handleClientHello(const vso_message_t &msg);
    void sendSnapshot(uint32_t snapshotId);
    void sendAckOrNack(uint8_t refSeq, uint8_t refMsgType, vso_status_t status);
    bool sendMessage(vso_message_t msg);

    void transitionToDisconnected(const std::string &reason);
    void housekeepingLoop();
    void log(const std::string &line) const;

    std::shared_ptr<vso::server_transport::ITransport> m_transport;
    std::shared_ptr<VmxBridge>                  m_bridge;
    ServerSessionConfig                         m_config;

    std::atomic<bool>         m_running{false};
    std::atomic<bool>         m_stopping{false};
    std::atomic<SessionState> m_state{SessionState::Disconnected};
    std::atomic<uint32_t>     m_sessionEpoch{0u};

    mutable std::mutex                    m_stateMutex;
    std::condition_variable               m_housekeepingCv;
    std::chrono::steady_clock::time_point m_lastClientActivity{};
    std::chrono::steady_clock::time_point m_lastPeakFlush{};
    std::chrono::milliseconds             m_activePeakPeriod{125};
    uint32_t                              m_nextSnapshotId = 0u;
    uint32_t                              m_snapshotsSent  = 0u;
    uint32_t                              m_commandsHandled = 0u;

    mutable std::mutex  m_rxMutex;
    vso_frame_decoder_t m_decoder{};

    mutable std::mutex m_txMutex;
    uint8_t            m_txSeq    = 0u;
    uint32_t           m_framesTx = 0u;

    std::thread m_housekeepingThread;
};

} // namespace vso::server
