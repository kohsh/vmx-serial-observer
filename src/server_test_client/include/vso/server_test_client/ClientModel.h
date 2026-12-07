/**
 * @file ClientModel.h
 * @brief Client-side VSO protocol state machine, audio state mirror, and
 *        command API.
 *
 * @defgroup vso_server_test_client Server Test Client (C++20)
 * @brief Host mock client core (`vso::server_test_client::ClientModel`),
 *        headless scripted CLI, and interactive FTXUI front-end.
 * @{
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/server_transport/ITransport.h>
#include <vso/wire_protocol/frame.h>
#include <vso/wire_protocol/vmx_serial_if.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace vso::server_test_client
{

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

/** @brief Connection and synchronization lifecycle state of ClientModel. */
enum class ClientState : uint8_t
{
    /** @brief Underlying transport is closed or heartbeat timed out. */
    Disconnected,
    /** @brief Transport link is up; waiting for `VSO_MSG_SERVER_HELLO`. */
    Handshaking,
    /** @brief Handshake succeeded; receiving initial snapshot frames. */
    Syncing,
    /** @brief Snapshot synchronized; live deltas, peaks, and commands
     *         active. */
    Connected,
};

/** @brief Client-side mirror of a remote audio output device. */
struct DeviceInfo
{
    uint16_t    handle = VSO_INVALID_HANDLE;      /**< Server-assigned device
                                                      handle. */
    std::string name;                             /**< UTF-8 display name. */
    uint8_t     state = VSO_DEVICE_STATE_UNKNOWN; /**< `vsoDeviceState_t`. */
    bool        bIsDefault = false; /**< True if OS default output device. */
    vsoUq115_t  volume     = VSO_UQ1_15_ZERO; /**< Master volume in UQ1.15. */
    bool        bIsMuted   = false;           /**< Current mute flag. */
    vsoUq115_t  peak       = VSO_UQ1_15_ZERO; /**< Most recent peak sample in
                                                   UQ1.15. */
};

/** @brief Client-side mirror of a remote audio session belonging to a device.
 */
struct SessionInfo
{
    uint16_t    handle       = VSO_INVALID_HANDLE; /**< Server-assigned
                                                             session handle. */
    uint16_t    deviceHandle = VSO_INVALID_HANDLE; /**< Parent audio device
                                                             handle. */
    uint32_t    processId    = 0U;                 /**< Owning OS process ID. */
    std::string name; /**< UTF-8 application/session name. */
    uint8_t     state             = VSO_SESSION_STATE_UNKNOWN; /**<
                                                                    `vsoSessionState_t`.
                                                                  */
    uint8_t     controlCapability = VSO_CONTROL_UNSUPPORTED;   /**<
                                                                  `vsoControlCapability_t`.
                                                                */
    bool        bIsSystemSounds   = false; /**< True for OS system-sounds
                                             session. */
    vsoUq115_t  volume            = VSO_UQ1_15_ZERO; /**< Session volume in
                                                       UQ1.15. */
    bool        bIsMuted          = false;           /**< Current mute flag. */
    vsoUq115_t  peak = VSO_UQ1_15_ZERO; /**< Most recent peak sample
                                                       in UQ1.15. */
};

/** @brief Cumulative transport, framing, and protocol telemetry tracked by
 *         ClientModel. */
struct ClientStats
{
    uint32_t framesRx           = 0U; /**< Total CRC-verified frames decoded
                                           from server. */
    uint32_t framesTx           = 0U; /**< Total frames sent to server. */
    uint32_t crcErrors          = 0U; /**< Incoming frames rejected for CRC
                                           mismatch. */
    uint32_t cobsErrors         = 0U; /**< Incoming frames rejected for invalid
                                           COBS encoding. */
    uint32_t snapshotsCompleted = 0U; /**< Completed `VSO_MSG_SNAPSHOT_BEGIN` ..
                                           `VSO_MSG_SNAPSHOT_END` cycles. */
    uint32_t acksReceived       = 0U; /**< `VSO_MSG_ACK` replies received. */
    uint32_t nacksReceived      = 0U; /**< `VSO_MSG_NACK` replies received. */
    uint32_t peakBatchesRx      = 0U; /**< `VSO_MSG_PEAK_BATCH` frames
                                           processed. */
    uint32_t sessionEpoch       = 0U; /**< Active session epoch reported by
                                           `VSO_MSG_SERVER_HELLO`. */
    uint16_t activePeakPeriodMs = 0U; /**< Active peak sampling period in ms
                                           reported by server. */
    int64_t  lastRttMs          = -1; /**< Most recent `VSO_MSG_PING` /
                                           `VSO_MSG_PONG` round-trip time in ms
                                           (`-1` if none). */
};

/** @brief Single human-readable entry in the rolling live serial protocol feed.
 */
struct ProtocolEvent
{
    std::string timestamp; /**< Local wall-clock time (`HH:MM:SS.mmm`). */
    std::string direction; /**< `"TX"`, `"RX"`, or `"SYS"`. */
    std::string msgType;   /**< Wire message or lifecycle event name. */
    std::string detail;    /**< Decoded summary of key fields (handles, volumes,
                                status). */
};

/**
 * @brief Immutable point-in-time snapshot of all client state for lock-free UI
 *        rendering.
 */
struct ClientSnapshot
{
    ClientState                state = ClientState::Disconnected;
    std::string                endpoint;
    std::vector<DeviceInfo>    devices;
    std::vector<SessionInfo>   sessions;
    ClientStats                stats;
    std::vector<ProtocolEvent> recentEvents;
};

/** @brief Configuration parameters for ClientModel handshaking, heartbeats, and
 *         log buffering. */
struct ClientModelConfig
{
    uint16_t                  requestedPeakPeriodMs = 125U; /**< Peak period
                                                                 requested in
                                                                 `VSO_MSG_CLIENT_HELLO`
                                                                 (ms). */
    std::chrono::milliseconds pingInterval =
        std::chrono::milliseconds(1000); /**< Periodic heartbeat `VSO_MSG_PING`
                                              cadence. */
    std::chrono::milliseconds heartbeatTimeout =
        std::chrono::milliseconds(3500); /**< Server inactivity timeout (`0ms`
                                              disables). */
    std::chrono::milliseconds housekeepingTick =
        std::chrono::milliseconds(50); /**< Background housekeeping loop
                                            period. */
    size_t maxProtocolEvents = 200U;   /**< Rolling capacity of
                                            `ClientSnapshot::recentEvents`. */
    bool   bLogPeakBatches   = false;  /**< When true, logs every
                                            `VSO_MSG_PEAK_BATCH` frame in the
                                            event feed. */
};

/**
 * @brief Asynchronous notification callbacks emitted by ClientModel.
 *
 * @note Callbacks fire on transport I/O or housekeeping threads; UI front-ends
 *       must marshal updates onto their own event loop (e.g.
 *       `ftxui::ScreenInteractive::PostEvent`).
 */
struct ClientCallbacks
{
    std::function<void(ClientState)> onStateChanged; /**< Fired on `ClientState`
                                                          transitions. */
    std::function<void()> onModelUpdated; /**< Fired whenever devices, sessions,
                                               peaks, or stats change. */
    std::function<void(uint32_t epoch, size_t devs, size_t sess)>
        onSnapshotComplete; /**< Fired when `VSO_MSG_SNAPSHOT_END` finishes
                                 syncing. */
    std::function<void(const ProtocolEvent &)> onProtocolEvent; /**< Fired for
                                                                     each
                                                                     recorded
                                                                     `TX`/`RX`/`SYS`
                                                                     protocol
                                                                     event. */
};

/**
 * @brief Protocol client state machine and live audio-state mirror for
 *        `server_test_client`.
 *
 * Speaks the @ref vso_wire_protocol framing and message layer over any
 * `vso::server_transport::ITransport` (TCP, serial/PTY, or
 * `vso::server_transport::InMemoryTransport`), exposing thread-safe state
 * snapshots (`ClientSnapshot`) and control commands for both headless CLI
 * (`runHeadless()`) and interactive FTXUI (`runInteractive()`) front-ends.
 */
class ClientModel
{
  public:
    /**
     * @brief Constructs a client model bound to @p pTransport.
     * @param pTransport Underlying byte transport.
     * @param config     Handshake, heartbeat, and protocol log settings.
     */
    explicit ClientModel(
        std::shared_ptr<vso::server_transport::ITransport> pTransport,
        ClientModelConfig                                  config = {});
    ~ClientModel();

    ClientModel(const ClientModel &)            = delete;
    ClientModel &operator=(const ClientModel &) = delete;

    /** @brief Registers or clears asynchronous state and protocol callbacks. */
    void setCallbacks(ClientCallbacks callbacks);

    /**
     * @brief Starts the underlying transport and housekeeping thread.
     * @return true if the transport started successfully, false otherwise.
     */
    bool start();

    /** @brief Stops housekeeping and the underlying transport cleanly.
     *         Idempotent. */
    void stop();

    /** @brief Returns the current connection/sync state. Thread-safe. */
    [[nodiscard]] ClientState state() const;

    /** @brief Captures a consistent copy of devices, sessions, stats, and
     *         recent events. Thread-safe. */
    [[nodiscard]] ClientSnapshot snapshot() const;

    /** @brief Sends `VSO_MSG_SET_DEVICE_VOLUME` for @p handle with normalized
     *         @p volume in `[0.0, 1.0]`. */
    bool setDeviceVolume(uint16_t handle, float volume);

    /** @brief Sends `VSO_MSG_SET_DEVICE_MUTE` for @p handle. */
    bool setDeviceMute(uint16_t handle, bool bMuted);

    /** @brief Sends `VSO_MSG_SET_SESSION_VOLUME` for @p handle with normalized
     *         @p volume in `[0.0, 1.0]`. */
    bool setSessionVolume(uint16_t handle, float volume);

    /** @brief Sends `VSO_MSG_SET_SESSION_MUTE` for @p handle. */
    bool setSessionMute(uint16_t handle, bool bMuted);

    /** @brief Sends `VSO_MSG_SET_PEAK_PERIOD` (`0` disables peak updates). */
    bool setPeakPeriod(uint16_t periodMs);

    /** @brief Requests an atomic full snapshot (`VSO_MSG_REQUEST_SNAPSHOT`). */
    bool requestSnapshot();

    /** @brief Sends an unsolicited `VSO_MSG_CLIENT_HELLO` to simulate a client
     *         reboot/resync. */
    bool rehandshake();

    /** @brief Sends an immediate heartbeat `VSO_MSG_PING` to measure RTT. */
    bool sendPing();

  private:
    void onTransportConnected();
    void onTransportDisconnected(const std::string &reason);
    void onTransportBytes(std::span<const uint8_t> data);
    void handleMessage(const vsoMessage_t &msg);
    void handleSnapshotEnd(const vsoSnapshotEnd_t               &snapshotEnd,
                           std::chrono::steady_clock::time_point now);
    void handleAckNack(const vsoMessage_t &msg);
    void handleDeviceAdded(const vsoDeviceAdded_t &added);
    void handleDeviceUpdated(const vsoDeviceUpdated_t &updated);
    void handleSessionAdded(const vsoSessionAdded_t &added);
    void handleSessionUpdated(const vsoSessionUpdated_t &updated);
    void handlePeakBatch(const vsoPeakBatch_t &batch);

    bool sendMessage(vsoMessage_t msg, const std::string &detail);
    void setState(ClientState newState);
    void recordEvent(const std::string &dir, const std::string &type,
                     const std::string &detail);
    void notifyModelUpdated();
    void housekeepingLoop();
    [[nodiscard]] uint32_t        nowMillis32() const;
    [[nodiscard]] ClientCallbacks copyCallbacks() const;

    std::shared_ptr<vso::server_transport::ITransport> m_pTransport;
    ClientModelConfig                                  m_config;
    std::chrono::steady_clock::time_point              m_startTime;

    std::atomic<bool>        m_bRunning{false};
    std::atomic<bool>        m_bStopping{false};
    std::atomic<ClientState> m_state{ClientState::Disconnected};

    mutable std::mutex m_cbMutex;
    ClientCallbacks    m_callbacks;

    mutable std::mutex                    m_mutex;
    std::condition_variable               m_cv;
    std::map<uint16_t, DeviceInfo>        m_devices;
    std::map<uint16_t, SessionInfo>       m_sessions;
    std::deque<ProtocolEvent>             m_events;
    ClientStats                           m_stats{};
    uint32_t                              m_activeSnapshotId = 0U;
    std::chrono::steady_clock::time_point m_lastServerActivity;
    std::chrono::steady_clock::time_point m_lastPingSent;
    std::chrono::steady_clock::time_point m_lastHelloSent;

    mutable std::mutex m_rxMutex;
    vsoFrameDecoder_t  m_decoder{};

    mutable std::mutex m_txMutex;
    uint8_t            m_txSeq = 1U;

    std::thread m_housekeepingThread;
};

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

/** @name Enum-to-String Formatting Helpers
 * @{ */
const char *clientStateToString(ClientState state);
const char *deviceStateToString(uint8_t state);
const char *sessionStateToString(uint8_t state);
const char *controlCapabilityToString(uint8_t capability);
const char *statusToString(uint8_t status);
const char *msgTypeToString(uint8_t msgType);
/** @} */

} // namespace vso::server_test_client

/** @} */ /* end of vso_server_test_client */
