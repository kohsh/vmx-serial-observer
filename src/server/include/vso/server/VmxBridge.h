/**
 * @file VmxBridge.h
 * @brief Thread-safe adapter bridging [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html)
 *        observers and commands to @ref vso_wire_protocol messages.
 *
 * @defgroup vso_server Host Server (C++20)
 * @brief Host-side `vso::server::VmxBridge`, `vso::server::ServerSession`, and CLI daemon (`server/main.cpp`).
 * @{
 */
#pragma once

#include <vso/wire_protocol/vmx_serial_if.h>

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
 * @brief Bridges a [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html)
 *        instance to compact @ref vso_wire_protocol messages.
 *
 * Maintains a thread-safe bidirectional registry mapping OS string IDs to compact
 * monotonic 16-bit handles, caches current audio state for atomic snapshots,
 * emits incremental delta messages, coalesces dirty peak samples into `VSO_MSG_PEAK_BATCH`
 * frames, and dispatches incoming client control commands back into [`vmx`](https://kohsh.github.io/vmx/).
 *
 * @note Observer callbacks are never invoked while holding the internal mutex, preventing
 *       lock-order inversions with `vso::server::ServerSession` or OS audio threads.
 */
class VmxBridge
{
public:
    /** @brief Callback invoked with each live device/session delta message (`vso_message_t`). */
    using EventCallback = std::function<void(const vso_message_t &msg)>;

    /**
     * @brief Constructs a bridge bound to @p mixer (does not attach observers until start()).
     * @param mixer Underlying [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html) implementation (OS or mock).
     */
    explicit VmxBridge(std::shared_ptr<vmx::VolumeMixer> mixer);
    ~VmxBridge();

    VmxBridge(const VmxBridge &)            = delete;
    VmxBridge &operator=(const VmxBridge &) = delete;

    /**
     * @brief Registers a callback invoked whenever live device/session deltas occur.
     * @param callback Delta listener (pass empty `EventCallback` to clear).
     */
    void setEventCallback(EventCallback callback);

    /**
     * @brief Attaches observers to [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html)
     *        and seeds currently known devices/sessions.
     */
    void start();

    /**
     * @brief Detaches all observers and pauses peak sampling on [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html).
     */
    void stop();

    /**
     * @brief Enables or disables peak sampling on the underlying [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html).
     * @param period Peak sampling interval; passing `0ms` pauses peak sampling
     *               (e.g. while no client is connected).
     */
    void setActivePeakSamplingPeriod(std::chrono::milliseconds period);

    /**
     * @brief Builds an atomic snapshot sequence of all currently tracked devices and sessions.
     *
     * Emits `VSO_MSG_SNAPSHOT_BEGIN`, one `VSO_MSG_DEVICE_ADDED` per device, one
     * `VSO_MSG_SESSION_ADDED` per session, and a closing `VSO_MSG_SNAPSHOT_END`.
     *
     * @param snapshotId Monotonic snapshot identifier matched between begin and end frames.
     * @return Ordered vector of `vso_message_t` frames ready to serialize.
     */
    std::vector<vso_message_t> buildSnapshot(uint32_t snapshotId) const;

    /**
     * @brief Drains accumulated dirty peak samples into one or more `VSO_MSG_PEAK_BATCH` messages.
     * @return Zero or more packed `VSO_MSG_PEAK_BATCH` frames (at most `VSO_MAX_PEAK_BATCH_ENTRIES` each).
     */
    std::vector<vso_message_t> drainPeakBatches();

    /**
     * @brief Executes a client control command against the tracked `vmx` objects.
     *
     * Supports `VSO_MSG_SET_DEVICE_VOLUME`, `VSO_MSG_SET_DEVICE_MUTE`,
     * `VSO_MSG_SET_SESSION_VOLUME`, `VSO_MSG_SET_SESSION_MUTE`, and `VSO_MSG_SET_PEAK_PERIOD`.
     *
     * @param cmd Decoded client command message.
     * @return `VSO_STATUS_OK` on success, `VSO_STATUS_ERR_NOT_FOUND` for stale handles,
     *         `VSO_STATUS_ERR_UNSUPPORTED` / `VSO_STATUS_ERR_BACKEND_FAILED`, or
     *         `VSO_STATUS_ERR_UNKNOWN_MSG`.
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

/** @} */ /* end of vso_server */
