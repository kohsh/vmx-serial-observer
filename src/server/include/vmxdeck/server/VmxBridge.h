/**
 * @file VmxBridge.h
 * @brief Thread-safe adapter bridging
 *        [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html)
 *        observers and commands to @ref vmxdeck_wire_protocol messages.
 *
 * @defgroup vmxdeck_server Host Server (C++20)
 * @brief Host-side `vmxdeck::server::VmxBridge`, `vmxdeck::server::ServerSession`, and
 *        CLI daemon (`server/main.cpp`).
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/VolumeMixer.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/mixer_host/PeakRateRequest.h>
#include <vmxdeck/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace vmxdeck::server
{

/**
 * @brief Bridges a
 *        [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html)
 *        instance to compact @ref vmxdeck_wire_protocol messages.
 *
 * Maintains a thread-safe bidirectional registry mapping OS string IDs to
 * compact monotonic 16-bit handles, caches current audio state for atomic
 * snapshots, emits incremental delta messages, coalesces dirty peak samples
 * into `VMXDECK_MSG_PEAK_BATCH` frames, and dispatches incoming client control
 * commands back into [`vmx`](https://kohsh.github.io/vmx/).
 *
 * @note Observer callbacks are never invoked while holding the internal mutex,
 *       preventing lock-order inversions with `vmxdeck::server::ServerSession` or
 *       OS audio threads.
 */
class VmxBridge
{
  public:
    /**
     * @brief Callback invoked with each live device/session delta message
     *        (`vmxDeckMessage_t`).
     */
    using EventCallback = std::function<void(const vmxDeckMessage_t &msg)>;

    /**
     * @brief Constructs a bridge on @p pHost's shared mixer (does not attach
     *        observers until start()).
     *
     * Several bridges (one per client) and other observers may share one
     * host. The bridge registers its own `vmxdeck::mixer_host::PeakRateRequest`
     * (initially 0 ms) and never sets the mixer's peak period directly.
     * @param pHost Host owning the
     *              [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html)
     *              (OS or mock).
     */
    explicit VmxBridge(std::shared_ptr<vmxdeck::mixer_host::MixerHost> pHost);
    ~VmxBridge();

    VmxBridge(const VmxBridge &)            = delete;
    VmxBridge &operator=(const VmxBridge &) = delete;

    /**
     * @brief Registers a callback invoked whenever live device/session deltas
     *        occur.
     *
     * Blocks until every invocation of the previous callback that is already
     * running on other threads has returned, so after this call the caller
     * may safely destroy anything the previous callback captured. When called
     * from inside a callback it does not wait for that callback itself.
     *
     * @param callback Delta listener (pass empty `EventCallback` to clear).
     */
    void setEventCallback(EventCallback callback);

    /**
     * @brief Attaches observers to
     *        [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html)
     *        and seeds currently known devices/sessions.
     */
    void start();

    /**
     * @brief Detaches all observers and withdraws this bridge's demand for
     *        peaks (its request drops to 0 ms; other consumers keep theirs).
     */
    void stop();

    /**
     * @brief Sets this bridge's peak rate request on the shared
     *        `vmxdeck::mixer_host::MixerHost`.
     * @param period Wanted peak sampling interval; `0ms` withdraws this
     *               bridge's demand (e.g. while no client is connected). The
     *               mixer runs at the shortest period any consumer requests.
     */
    void setActivePeakSamplingPeriod(std::chrono::milliseconds period);

    /**
     * @brief Builds an atomic snapshot sequence of all currently tracked
     *        devices and sessions.
     *
     * Emits `VMXDECK_MSG_SNAPSHOT_BEGIN`, one `VMXDECK_MSG_DEVICE_ADDED` per device,
     * one `VMXDECK_MSG_SESSION_ADDED` per session, and a closing
     * `VMXDECK_MSG_SNAPSHOT_END`.
     *
     * @param snapshotId Monotonic snapshot identifier matched between begin and
     *                   end frames.
     * @return Ordered vector of `vmxDeckMessage_t` frames ready to serialize.
     */
    [[nodiscard]] std::vector<vmxDeckMessage_t>
    buildSnapshot(uint32_t snapshotId) const;

    /**
     * @brief Drains accumulated dirty peak samples into one or more
     *        `VMXDECK_MSG_PEAK_BATCH` messages.
     * @return Zero or more packed `VMXDECK_MSG_PEAK_BATCH` frames (at most
     *         `VMXDECK_MAX_PEAK_BATCH_ENTRIES` each).
     */
    std::vector<vmxDeckMessage_t> drainPeakBatches();

    /**
     * @brief Executes a client control command against the tracked `vmx`
     *        objects.
     *
     * Supports `VMXDECK_MSG_SET_DEVICE_VOLUME`, `VMXDECK_MSG_SET_DEVICE_MUTE`,
     * `VMXDECK_MSG_SET_SESSION_VOLUME`, `VMXDECK_MSG_SET_SESSION_MUTE`, and
     * `VMXDECK_MSG_SET_PEAK_PERIOD`.
     *
     * @param cmd Decoded client command message.
     * @return `VMXDECK_STATUS_OK` on success, `VMXDECK_STATUS_ERR_NOT_FOUND` for stale
     *         handles, `VMXDECK_STATUS_ERR_UNSUPPORTED` /
     *         `VMXDECK_STATUS_ERR_BACKEND_FAILED`, or `VMXDECK_STATUS_ERR_UNKNOWN_MSG`.
     */
    vmxDeckStatus_t executeCommand(const vmxDeckMessage_t &cmd);

  private:
    class MixerObserver;
    class DeviceObserver;
    class SessionObserver;
    class OwnerLink;

    struct DeviceRecord
    {
        uint16_t                        handle = VMXDECK_INVALID_HANDLE;
        std::string                     id;
        std::weak_ptr<vmx::AudioDevice> pWeakDevice;
        std::shared_ptr<DeviceObserver> pObserver;

        std::string    name;
        uint8_t        state      = VMXDECK_DEVICE_STATE_UNKNOWN;
        uint8_t        bIsDefault = 0U;
        vmxDeckUq115_t volume     = VMXDECK_UQ1_15_ZERO;
        uint8_t        bIsMuted   = 0U;
        vmxDeckUq115_t lastPeak   = VMXDECK_UQ1_15_ZERO;
    };

    struct SessionRecord
    {
        uint16_t                         handle       = VMXDECK_INVALID_HANDLE;
        uint16_t                         deviceHandle = VMXDECK_INVALID_HANDLE;
        std::string                      deviceId;
        std::string                      sessionId;
        std::weak_ptr<vmx::AudioSession> pWeakSession;
        std::shared_ptr<SessionObserver> pObserver;

        uint32_t       processId = 0U;
        std::string    name;
        uint8_t        state             = VMXDECK_SESSION_STATE_UNKNOWN;
        uint8_t        controlCapability = VMXDECK_CONTROL_UNSUPPORTED;
        uint8_t        bIsSystemSounds   = 0U;
        vmxDeckUq115_t volume            = VMXDECK_UQ1_15_ZERO;
        uint8_t        bIsMuted          = 0U;
        vmxDeckUq115_t lastPeak          = VMXDECK_UQ1_15_ZERO;
    };

    uint16_t allocateHandleLocked();
    void     emitEvent(const vmxDeckMessage_t &msg);
    void     finishEmit();

    void onDeviceAdded(
        const std::string              &deviceId,
        std::weak_ptr<vmx::AudioDevice> pWeakDevice
    );
    void onDeviceRemoved(const std::string &deviceId);
    void onDeviceNameChanged(uint16_t deviceHandle, const std::string &name);
    void
    onDeviceStateChanged(uint16_t deviceHandle, vmx::AudioDevice::State state);
    void onDeviceDefaultChanged(uint16_t deviceHandle, bool bIsDefault);
    void onDeviceVolumeChanged(uint16_t deviceHandle, float volume);
    void onDeviceMuteChanged(uint16_t deviceHandle, bool bIsMuted);
    void onDevicePeakSample(uint16_t deviceHandle, float peak);

    void onSessionAdded(
        uint16_t                         deviceHandle,
        const std::string               &deviceId,
        const std::string               &sessionId,
        std::weak_ptr<vmx::AudioSession> pWeakSession
    );
    void onSessionRemoved(uint16_t deviceHandle, const std::string &sessionId);
    void onSessionNameChanged(uint16_t sessionHandle, const std::string &name);
    void onSessionStateChanged(
        uint16_t                 sessionHandle,
        vmx::AudioSession::State state
    );
    void onSessionControlCapabilityChanged(
        uint16_t                             sessionHandle,
        vmx::AudioSession::ControlCapability capability
    );
    void onSessionVolumeChanged(uint16_t sessionHandle, float volume);
    void onSessionMuteChanged(uint16_t sessionHandle, bool bIsMuted);
    void onSessionPeakSample(uint16_t sessionHandle, float peak);

    static uint8_t toWireDeviceState(vmx::AudioDevice::State state);
    static uint8_t toWireSessionState(vmx::AudioSession::State state);
    static uint8_t
    toWireControlCapability(vmx::AudioSession::ControlCapability capability);
    static vmxDeckMessage_t makeDeviceAddedMsg(const DeviceRecord &rec);
    static vmxDeckMessage_t makeSessionAddedMsg(const SessionRecord &rec);

    std::shared_ptr<vmxdeck::mixer_host::MixerHost> m_pHost;
    std::shared_ptr<vmx::VolumeMixer>               m_pMixer;

    std::mutex m_peakMutex; /**< Guards m_peakRequest across threads. */
    vmxdeck::mixer_host::PeakRateRequest m_peakRequest;
    std::shared_ptr<MixerObserver>       m_pMixerObserver;
    /** The observers' way back to this bridge; guarded by m_mutex, created by
     *  start() and cut by stop(). */
    std::shared_ptr<OwnerLink> m_pLink;

    mutable std::mutex m_cbMutex;
    EventCallback      m_eventCallback;
    std::condition_variable
           m_cbIdleCv;        /**< Signalled when m_cbInFlight drops. */
    size_t m_cbInFlight = 0U; /**< emitEvent() calls running a callback copy. */

    mutable std::mutex                                     m_mutex;
    bool                                                   m_bStarted   = false;
    uint16_t                                               m_nextHandle = 1U;
    std::map<uint16_t, DeviceRecord>                       m_devicesByHandle;
    std::map<std::string, uint16_t>                        m_deviceIdToHandle;
    std::map<uint16_t, SessionRecord>                      m_sessionsByHandle;
    std::map<std::pair<uint16_t, std::string>, uint16_t>   m_sessionKeyToHandle;
    std::map<std::pair<uint8_t, uint16_t>, vmxDeckUq115_t> m_dirtyPeaks;
};

} // namespace vmxdeck::server

/** @} */ /* end of vmxdeck_server */
