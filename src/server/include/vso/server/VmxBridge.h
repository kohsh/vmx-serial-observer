#pragma once

#include <vso/protocol/vmx_serial_if.h>

#include <vmx/VolumeMixer.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace vso::server
{

/**
 * @brief Bridges a vmx::VolumeMixer instance to compact vso_protocol messages.
 *
 * Maintains a thread-safe bidirectional registry mapping OS string IDs to compact
 * monotonic uint16_t handles, caches current audio state for atomic snapshots,
 * emits incremental delta messages, coalesces dirty peak samples into PEAK_BATCH
 * frames, and dispatches incoming client control commands back into vmx.
 */
class VmxBridge
{
public:
    using EventCallback = std::function<void(const vso_message_t &msg)>;

    explicit VmxBridge(std::shared_ptr<vmx::VolumeMixer> mixer);
    ~VmxBridge();

    VmxBridge(const VmxBridge &)            = delete;
    VmxBridge &operator=(const VmxBridge &) = delete;

    /**
     * @brief Registers a callback invoked whenever live device/session deltas occur.
     */
    void setEventCallback(EventCallback callback);

    /**
     * @brief Attaches observers to the VolumeMixer and seeds currently known devices/sessions.
     */
    void start();

    /**
     * @brief Detaches all observers and pauses peak sampling on the VolumeMixer.
     */
    void stop();

    /**
     * @brief Enables/disables peak sampling on the underlying VolumeMixer.
     *
     * Passing 0ms pauses peak sampling (e.g. while no client is connected).
     */
    void setActivePeakSamplingPeriod(std::chrono::milliseconds period);

    /**
     * @brief Builds an atomic snapshot sequence:
     *        SNAPSHOT_BEGIN -> DEVICE_ADDED* -> SESSION_ADDED* -> SNAPSHOT_END.
     */
    std::vector<vso_message_t> buildSnapshot(uint32_t snapshotId) const;

    /**
     * @brief Drains accumulated dirty peak samples into one or more PEAK_BATCH messages.
     */
    std::vector<vso_message_t> drainPeakBatches();

    /**
     * @brief Executes a client control command (SET_*_VOLUME, SET_*_MUTE, SET_PEAK_PERIOD).
     */
    vso_status_t executeCommand(const vso_message_t &cmd);

private:
    class MixerObserver;
    class DeviceObserver;
    class SessionObserver;

    struct DeviceRecord
    {
        uint16_t                         handle    = VSO_INVALID_HANDLE;
        std::string                      id;
        std::weak_ptr<vmx::AudioDevice>  weakDevice;
        std::shared_ptr<DeviceObserver>  observer;

        std::string        name;
        uint8_t            state      = VSO_DEVICE_STATE_UNKNOWN;
        uint8_t            isDefault  = 0u;
        vso_uq1_15_t       volume     = VSO_UQ1_15_ZERO;
        uint8_t            isMuted    = 0u;
        vso_uq1_15_t       lastPeak   = VSO_UQ1_15_ZERO;
    };

    struct SessionRecord
    {
        uint16_t                          handle            = VSO_INVALID_HANDLE;
        uint16_t                          deviceHandle      = VSO_INVALID_HANDLE;
        std::string                       deviceId;
        std::string                       sessionId;
        std::weak_ptr<vmx::AudioSession>  weakSession;
        std::shared_ptr<SessionObserver>  observer;

        uint32_t           processId         = 0u;
        std::string        name;
        uint8_t            state             = VSO_SESSION_STATE_UNKNOWN;
        uint8_t            controlCapability = VSO_CONTROL_UNSUPPORTED;
        uint8_t            isSystemSounds    = 0u;
        vso_uq1_15_t       volume            = VSO_UQ1_15_ZERO;
        uint8_t            isMuted           = 0u;
        vso_uq1_15_t       lastPeak          = VSO_UQ1_15_ZERO;
    };

    uint16_t allocateHandleLocked();
    void emitEvent(const vso_message_t &msg);

    void onDeviceAdded(const std::string &deviceId, std::weak_ptr<vmx::AudioDevice> weakDevice);
    void onDeviceRemoved(const std::string &deviceId);
    void onDeviceNameChanged(uint16_t deviceHandle, const std::string &name);
    void onDeviceStateChanged(uint16_t deviceHandle, vmx::AudioDevice::State state);
    void onDeviceDefaultChanged(uint16_t deviceHandle, bool isDefault);
    void onDeviceVolumeChanged(uint16_t deviceHandle, float volume);
    void onDeviceMuteChanged(uint16_t deviceHandle, bool isMuted);
    void onDevicePeakSample(uint16_t deviceHandle, float peak);

    void onSessionAdded(
        uint16_t                         deviceHandle,
        const std::string               &deviceId,
        const std::string               &sessionId,
        std::weak_ptr<vmx::AudioSession> weakSession);
    void onSessionRemoved(uint16_t deviceHandle, const std::string &sessionId);
    void onSessionNameChanged(uint16_t sessionHandle, const std::string &name);
    void onSessionStateChanged(uint16_t sessionHandle, vmx::AudioSession::State state);
    void onSessionControlCapabilityChanged(
        uint16_t                             sessionHandle,
        vmx::AudioSession::ControlCapability capability);
    void onSessionVolumeChanged(uint16_t sessionHandle, float volume);
    void onSessionMuteChanged(uint16_t sessionHandle, bool isMuted);
    void onSessionPeakSample(uint16_t sessionHandle, float peak);

    static uint8_t toWireDeviceState(vmx::AudioDevice::State state);
    static uint8_t toWireSessionState(vmx::AudioSession::State state);
    static uint8_t toWireControlCapability(vmx::AudioSession::ControlCapability capability);
    static vso_message_t makeDeviceAddedMsg(const DeviceRecord &rec);
    static vso_message_t makeSessionAddedMsg(const SessionRecord &rec);

    std::shared_ptr<vmx::VolumeMixer> m_mixer;
    std::shared_ptr<MixerObserver>    m_mixerObserver;

    mutable std::mutex m_cbMutex;
    EventCallback      m_eventCallback;

    mutable std::mutex                                              m_mutex;
    bool                                                            m_started    = false;
    uint16_t                                                        m_nextHandle = 1u;
    std::map<uint16_t, DeviceRecord>                                m_devicesByHandle;
    std::map<std::string, uint16_t>                                 m_deviceIdToHandle;
    std::map<uint16_t, SessionRecord>                               m_sessionsByHandle;
    std::map<std::pair<uint16_t, std::string>, uint16_t>            m_sessionKeyToHandle;
    std::map<std::pair<uint8_t, uint16_t>, vso_uq1_15_t>            m_dirtyPeaks;
};

} // namespace vso::server
