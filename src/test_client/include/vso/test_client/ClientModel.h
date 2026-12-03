#pragma once

#include <vso/protocol/frame.h>
#include <vso/protocol/vmx_serial_if.h>
#include <vso/transport/ITransport.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vso::test_client
{

enum class ClientState
{
    Disconnected,
    Handshaking,
    Syncing,
    Connected,
};

const char *clientStateToString(ClientState state);
const char *deviceStateToString(uint8_t state);
const char *sessionStateToString(uint8_t state);
const char *controlCapabilityToString(uint8_t capability);
const char *statusToString(uint8_t status);
const char *msgTypeToString(uint8_t msgType);

struct DeviceInfo
{
    uint16_t     handle    = VSO_INVALID_HANDLE;
    std::string  name;
    uint8_t      state     = VSO_DEVICE_STATE_UNKNOWN;
    bool         isDefault = false;
    vso_uq1_15_t volume    = VSO_UQ1_15_ZERO;
    bool         isMuted   = false;
    vso_uq1_15_t peak      = VSO_UQ1_15_ZERO;
};

struct SessionInfo
{
    uint16_t     handle            = VSO_INVALID_HANDLE;
    uint16_t     deviceHandle      = VSO_INVALID_HANDLE;
    uint32_t     processId         = 0u;
    std::string  name;
    uint8_t      state             = VSO_SESSION_STATE_UNKNOWN;
    uint8_t      controlCapability = VSO_CONTROL_UNSUPPORTED;
    bool         isSystemSounds    = false;
    vso_uq1_15_t volume            = VSO_UQ1_15_ZERO;
    bool         isMuted           = false;
    vso_uq1_15_t peak              = VSO_UQ1_15_ZERO;
};

struct ClientStats
{
    uint32_t framesRx           = 0u;
    uint32_t framesTx           = 0u;
    uint32_t crcErrors          = 0u;
    uint32_t cobsErrors         = 0u;
    uint32_t snapshotsCompleted = 0u;
    uint32_t acksReceived       = 0u;
    uint32_t nacksReceived      = 0u;
    uint32_t peakBatchesRx      = 0u;
    uint32_t sessionEpoch       = 0u;
    uint16_t activePeakPeriodMs = 0u;
    int64_t  lastRttMs          = -1;
};

struct ProtocolEvent
{
    std::string timestamp;
    std::string direction; // "TX", "RX", "SYS"
    std::string msgType;
    std::string detail;
};

struct ClientSnapshot
{
    ClientState                state = ClientState::Disconnected;
    std::string                endpoint;
    std::vector<DeviceInfo>    devices;
    std::vector<SessionInfo>   sessions;
    ClientStats                stats;
    std::vector<ProtocolEvent> recentEvents;
};

struct ClientModelConfig
{
    uint16_t                  requestedPeakPeriodMs = 125u;
    std::chrono::milliseconds pingInterval          = std::chrono::milliseconds(1000);
    std::chrono::milliseconds heartbeatTimeout      = std::chrono::milliseconds(3500);
    std::chrono::milliseconds housekeepingTick      = std::chrono::milliseconds(50);
    size_t                    maxProtocolEvents     = 200u;
    bool                      logPeakBatches        = false;
};

struct ClientCallbacks
{
    std::function<void(ClientState)>                                onStateChanged;
    std::function<void()>                                           onModelUpdated;
    std::function<void(uint32_t epoch, size_t devs, size_t sess)>   onSnapshotComplete;
    std::function<void(const ProtocolEvent &)>                      onProtocolEvent;
};

/**
 * @brief Protocol client state machine and live audio-state mirror for test_client.
 *
 * Speaks the vso_protocol framing and message layer over any ITransport (TCP,
 * serial/PTY, or InMemoryTransport), exposing thread-safe state snapshots and
 * control commands for both headless CLI and interactive FTXUI front-ends.
 */
class ClientModel
{
public:
    ClientModel(
        std::shared_ptr<vso::transport::ITransport> transport,
        ClientModelConfig                           config = {});
    ~ClientModel();

    ClientModel(const ClientModel &)            = delete;
    ClientModel &operator=(const ClientModel &) = delete;

    void setCallbacks(ClientCallbacks callbacks);

    bool start();
    void stop();

    ClientState    state() const;
    ClientSnapshot snapshot() const;

    bool setDeviceVolume(uint16_t handle, float volume);
    bool setDeviceMute(uint16_t handle, bool muted);
    bool setSessionVolume(uint16_t handle, float volume);
    bool setSessionMute(uint16_t handle, bool muted);
    bool setPeakPeriod(uint16_t periodMs);
    bool requestSnapshot();
    bool rehandshake();
    bool sendPing();

private:
    void onTransportConnected();
    void onTransportDisconnected(const std::string &reason);
    void onTransportBytes(std::span<const uint8_t> data);
    void handleMessage(const vso_message_t &msg);

    bool sendMessage(vso_message_t msg, const std::string &detail);
    void setState(ClientState newState);
    void recordEvent(const std::string &dir, const std::string &type, const std::string &detail);
    void notifyModelUpdated();
    void housekeepingLoop();
    uint32_t nowMillis32() const;
    ClientCallbacks copyCallbacks() const;

    std::shared_ptr<vso::transport::ITransport> m_transport;
    ClientModelConfig                           m_config;
    std::chrono::steady_clock::time_point       m_startTime;

    std::atomic<bool>        m_running{false};
    std::atomic<bool>        m_stopping{false};
    std::atomic<ClientState> m_state{ClientState::Disconnected};

    mutable std::mutex m_cbMutex;
    ClientCallbacks    m_callbacks;

    mutable std::mutex                    m_mutex;
    std::condition_variable               m_cv;
    std::map<uint16_t, DeviceInfo>        m_devices;
    std::map<uint16_t, SessionInfo>       m_sessions;
    std::deque<ProtocolEvent>             m_events;
    ClientStats                           m_stats{};
    uint32_t                              m_activeSnapshotId = 0u;
    std::chrono::steady_clock::time_point m_lastServerActivity{};
    std::chrono::steady_clock::time_point m_lastPingSent{};
    std::chrono::steady_clock::time_point m_lastHelloSent{};

    mutable std::mutex  m_rxMutex;
    vso_frame_decoder_t m_decoder{};

    mutable std::mutex m_txMutex;
    uint8_t            m_txSeq = 1u;

    std::thread m_housekeepingThread;
};

} // namespace vso::test_client
