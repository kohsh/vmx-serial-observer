/**
 * @file ServerSession.h
 * @ingroup vso_server
 * @brief Protocol session state machine linking a
 *        `vso::server_transport::ITransport` to `vso::server::VmxBridge`.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include <vso/server/VmxBridge.h>

/* ==== Library Includes ==================================================== */
#include <vso/server_transport/ITransport.h>
#include <vso/wire_protocol/frame.h>
#include <vso/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>

namespace vso::server
{

/** @brief High-level protocol session state from the server's perspective. */
enum class SessionState : uint8_t
{
    /** @brief No active handshaked client; peak sampling is paused. */
    Disconnected,
    /**
     * @brief Client completed `VSO_MSG_CLIENT_HELLO` handshake and receives
     *        live deltas/peaks.
     */
    Connected,
};

/** @brief What changed in a `vso::server::ServerSessionStatus` report. */
enum class SessionStatusKind : uint8_t
{
    /** @brief The transport link came up (port opened or client accepted);
     *         no handshake yet. */
    LinkUp,
    /** @brief A `VSO_MSG_CLIENT_HELLO` handshake completed (also on a
     *         re-handshake, with the new epoch). */
    SessionOpened,
    /** @brief A handshaked session ended (link drop or heartbeat timeout). */
    SessionClosed,
    /** @brief The transport link went down. */
    LinkDown,
};

/**
 * @brief One status change reported through
 *        `vso::server::ServerSessionConfig::statusCallback`.
 */
struct ServerSessionStatus
{
    SessionStatusKind kind = SessionStatusKind::LinkUp; /**< What changed. */
    std::string       endpoint;   /**< The transport's endpoint description. */
    uint32_t          epoch = 0U; /**< Session epoch (`SessionOpened`). */
    std::string       reason;     /**< Why (`SessionClosed`, `LinkDown`). */
};

/** @brief Tuning and diagnostic callback options for ServerSession. */
struct ServerSessionConfig
{
    std::chrono::milliseconds defaultPeakPeriod =
        std::chrono::milliseconds(125); /**< Default peak sampling interval when
                                             client requests 0. */
    std::chrono::milliseconds heartbeatTimeout =
        std::chrono::milliseconds(3000); /**< Client inactivity timeout in ms
                                              (`0ms` disables timeout). */
    std::chrono::milliseconds housekeepingTick =
        std::chrono::milliseconds(20); /**< Internal poll cadence for peak
                                            flushing and timeout checks. */
    std::function<void(const std::string &)>
        logCallback; /**< Optional sink for live server client-impression log
                        lines. */
    std::function<void(const ServerSessionStatus &)>
        statusCallback; /**< Optional sink for link and handshake changes, so
                           a host can show a client's status. Called on the
                           transport's or the session's own thread, with no
                           session lock held; not called for `stop()`. */
    std::function<uint32_t()>
        epochSource; /**< Optional source of session epochs, shared by a
                        host's sessions so epochs stay unique and increasing
                        across its clients. Empty: this session counts its
                        own, from 1. Must be thread-safe. */
};

/** @brief Snapshot of cumulative frame and command telemetry for
 * ServerSession. */
struct ServerSessionStats
{
    uint32_t framesRx   = 0U; /**< Total CRC-verified frames decoded from
                                   clients. */
    uint32_t framesTx   = 0U; /**< Total frames transmitted to clients. */
    uint32_t crcErrors  = 0U; /**< Incoming frames rejected for CRC mismatch. */
    uint32_t cobsErrors = 0U; /**< Incoming frames rejected for invalid COBS
                                   encoding. */
    uint32_t snapshotsSent   = 0U; /**< Full device/session snapshots sent. */
    uint32_t commandsHandled = 0U; /**< Client control commands processed. */
};

/**
 * @brief Protocol session state machine connecting a
 *        `vso::server_transport::ITransport` to `vso::server::VmxBridge`.
 *
 * Manages `VSO_MSG_CLIENT_HELLO` / `VSO_MSG_SERVER_HELLO` handshake, atomic
 * snapshot resyncs, heartbeat liveness timeouts, periodic `VSO_MSG_PEAK_BATCH`
 * flushing, and client command dispatch with `VSO_MSG_ACK` / `VSO_MSG_NACK`
 * replies. Survives client disconnects and restarts continuously while keeping
 * the underlying `vso::server::VmxBridge` warm.
 */
class ServerSession
{
  public:
    /**
     * @brief Constructs a session binding @p pTransport to @p pBridge.
     * @param pTransport Underlying byte transport
     *                   (`vso::server_transport::TcpServerTransport`,
     *                   `vso::server_transport::SerialTransport`, or
     *                   `vso::server_transport::InMemoryTransport`).
     * @param pBridge    Shared `vso::server::VmxBridge` managing OS audio
     *                   observers.
     * @param config     Peak period, heartbeat timeout, and logging
     *                   configuration.
     */
    ServerSession(
        std::shared_ptr<vso::server_transport::ITransport> pTransport,
        std::shared_ptr<VmxBridge>                         pBridge,
        ServerSessionConfig                                config = {}
    );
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
    [[nodiscard]] SessionState state() const;

    /** @brief Convenience check equivalent to `state() ==
     * SessionState::Connected`. */
    [[nodiscard]] bool isSessionConnected() const;

    /** @brief Returns the monotonic session epoch incremented on each
     * `VSO_MSG_CLIENT_HELLO`. */
    [[nodiscard]] uint32_t sessionEpoch() const;

    /** @brief Returns a thread-safe snapshot of cumulative frame and command
     * counters. */
    [[nodiscard]] ServerSessionStats stats() const;

  private:
    void onTransportConnected();
    void onTransportDisconnected(const std::string &reason);
    void onTransportBytes(std::span<const uint8_t> data);
    void onFrameDecoded(const uint8_t *pPacket, size_t packetLen);
    void onBridgeEvent(const vsoMessage_t &msg);

    void handleClientHello(const vsoMessage_t &msg);
    void sendSnapshot(uint32_t snapshotId);
    void sendAckOrNack(uint8_t refSeq, uint8_t refMsgType, vsoStatus_t status);
    bool sendMessage(vsoMessage_t msg);

    void transitionToDisconnected(const std::string &reason);
    void housekeepingLoop();
    void log(const std::string &line) const;
    void reportStatus(
        SessionStatusKind  kind,
        uint32_t           epoch,
        const std::string &reason
    ) const;

    std::shared_ptr<vso::server_transport::ITransport> m_pTransport;
    std::shared_ptr<VmxBridge>                         m_pBridge;
    ServerSessionConfig                                m_config;

    std::atomic<bool>         m_bRunning{false};
    std::atomic<bool>         m_bStopping{false};
    std::atomic<SessionState> m_state{SessionState::Disconnected};
    std::atomic<uint32_t>     m_sessionEpoch{0U};

    mutable std::mutex                    m_stateMutex;
    std::condition_variable               m_housekeepingCv;
    std::chrono::steady_clock::time_point m_lastClientActivity;
    std::chrono::steady_clock::time_point m_lastPeakFlush;
    std::chrono::milliseconds             m_activePeakPeriod{125};
    uint32_t                              m_nextSnapshotId  = 0U;
    uint32_t                              m_snapshotsSent   = 0U;
    uint32_t                              m_commandsHandled = 0U;

    mutable std::mutex m_rxMutex;
    vsoFrameDecoder_t  m_decoder{};

    mutable std::mutex m_txMutex;
    uint8_t            m_txSeq    = 0U;
    uint32_t           m_framesTx = 0U;

    std::thread m_housekeepingThread;
};

} // namespace vso::server
