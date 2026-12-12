/**
 * @file VmxBridge.cpp
 * @brief `vmxdeck::server::VmxBridge` handle registry, delta generation, and
 *        command dispatch. Observer adapters live in `VmxBridge*Observer.cpp`.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/server/VmxBridge.h>

#include "VmxBridgeDeviceObserver.h"
#include "VmxBridgeMixerObserver.h"
#include "VmxBridgeOwnerLink.h"
#include "VmxBridgeSessionObserver.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::server
{

/* ==== Internal Types ====================================================== */

namespace
{

/** @brief How many VmxBridge::emitEvent() callbacks this thread is inside. */
thread_local size_t emitDepthOnThread = 0U;

} // namespace

/* ==== Public Function Implementations ===================================== */

VmxBridge::VmxBridge
(
    std::shared_ptr<vmxdeck::mixer_host::MixerHost> pHost
)
: m_pHost(std::move(pHost))
{
    if (m_pHost)
    {
        m_pMixer = m_pHost->mixer();
        m_peakRequest =
            m_pHost->requestPeakPeriod(std::chrono::milliseconds(0));
    }
}

VmxBridge::~VmxBridge()
{
    try
    {
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

void
VmxBridge::setEventCallback
(
    EventCallback callback
)
{
    std::unique_lock<std::mutex> lock(m_cbMutex);
    m_eventCallback = std::move(callback);

    // Wait for in-flight callbacks on other threads (the one this thread may
    // be running, if any, is excluded to avoid waiting on itself).
    const size_t ownInFlight = emitDepthOnThread;
    m_cbIdleCv.wait(
        lock, [this, ownInFlight] { return m_cbInFlight <= ownInFlight; }
    );
}

void
VmxBridge::start()
{
    if (!m_pMixer)
    {
        return;
    }

    std::shared_ptr<MixerObserver> pMixerObs;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_bStarted)
        {
            return;
        }
        m_bStarted       = true;
        m_pLink          = std::make_shared<OwnerLink>(this);
        m_pMixerObserver = std::make_shared<MixerObserver>(m_pLink);
        pMixerObs        = m_pMixerObserver;
    }

    // Attach observer first so no device arrivals are missed, then seed
    // synchronously so buildSnapshot() has immediate access to existing devices
    // and sessions.
    m_pMixer->addObserver(pMixerObs, false);

    const auto devices = m_pMixer->getDevices();
    for (const auto &[deviceId, pWeakDevice] : devices)
    {
        onDeviceAdded(deviceId, pWeakDevice);
    }
}

void
VmxBridge::stop()
{
    std::shared_ptr<OwnerLink>     pLink;
    std::shared_ptr<MixerObserver> pMixerObs;
    std::vector<std::pair<
        std::weak_ptr<vmx::AudioDevice>, std::shared_ptr<DeviceObserver>>>
        devObservers;
    std::vector<std::pair<
        std::weak_ptr<vmx::AudioSession>, std::shared_ptr<SessionObserver>>>
        sessObservers;

    {
        const std::scoped_lock lock(m_mutex);
        if (!m_bStarted)
        {
            return;
        }
        m_bStarted = false;
        pLink      = std::move(m_pLink);
        pMixerObs  = std::move(m_pMixerObserver);

        for (auto &[handle, rec] : m_devicesByHandle)
        {
            devObservers.emplace_back(
                rec.pWeakDevice, std::move(rec.pObserver)
            );
        }
        for (auto &[handle, rec] : m_sessionsByHandle)
        {
            sessObservers.emplace_back(
                rec.pWeakSession, std::move(rec.pObserver)
            );
        }

        m_devicesByHandle.clear();
        m_deviceIdToHandle.clear();
        m_sessionsByHandle.clear();
        m_sessionKeyToHandle.clear();
        m_dirtyPeaks.clear();
    }

    setActivePeakSamplingPeriod(std::chrono::milliseconds(0));
    if (m_pMixer && pMixerObs)
    {
        m_pMixer->removeObserver(pMixerObs);
    }

    for (auto &[pWeakDev, pObs] : devObservers)
    {
        if (const auto pDev = pWeakDev.lock(); pDev && pObs)
        {
            pDev->removeObserver(pObs);
        }
    }

    for (auto &[pWeakSess, pObs] : sessObservers)
    {
        if (const auto pSess = pWeakSess.lock(); pSess && pObs)
        {
            pSess->removeObserver(pObs);
        }
    }

    // vmx may still deliver a notification it queued before the observers
    // went, or be delivering one now: cut the link, so a late one does
    // nothing and this waits for the one in progress (the bridge may be
    // destroyed right after stop() returns).
    pLink->cut();
}

void
VmxBridge::setActivePeakSamplingPeriod
(
    std::chrono::milliseconds period
)
{
    const std::scoped_lock lock(m_peakMutex);
    m_peakRequest.update(period);
}

std::vector<vmxDeckMessage_t>
VmxBridge::buildSnapshot
(
    uint32_t snapshotId
) const
{
    const std::scoped_lock lock(m_mutex);

    std::vector<vmxDeckMessage_t> msgs;
    msgs.reserve(2U + m_devicesByHandle.size() + m_sessionsByHandle.size());

    vmxDeckMessage_t begin{};
    begin.header.msgType                = VMXDECK_MSG_SNAPSHOT_BEGIN;
    begin.body.snapshotBegin.snapshotId = snapshotId;
    begin.body.snapshotBegin.deviceCount =
        static_cast<uint16_t>(m_devicesByHandle.size());
    begin.body.snapshotBegin.sessionCount =
        static_cast<uint16_t>(m_sessionsByHandle.size());
    msgs.push_back(begin);

    for (const auto &[handle, rec] : m_devicesByHandle)
    {
        msgs.push_back(makeDeviceAddedMsg(rec));
    }

    for (const auto &[handle, rec] : m_sessionsByHandle)
    {
        msgs.push_back(makeSessionAddedMsg(rec));
    }

    vmxDeckMessage_t end{};
    end.header.msgType              = VMXDECK_MSG_SNAPSHOT_END;
    end.body.snapshotEnd.snapshotId = snapshotId;
    msgs.push_back(end);

    return msgs;
}

std::vector<vmxDeckMessage_t>
VmxBridge::drainPeakBatches()
{
    std::map<std::pair<uint8_t, uint16_t>, vmxDeckUq115_t> pending;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_dirtyPeaks.empty())
        {
            return {};
        }
        pending.swap(m_dirtyPeaks);
    }

    std::vector<vmxDeckMessage_t> batches;
    vmxDeckMessage_t              current{};
    current.header.msgType = VMXDECK_MSG_PEAK_BATCH;

    for (const auto &[key, peak] : pending)
    {
        if (current.body.peakBatch.count == VMXDECK_MAX_PEAK_BATCH_ENTRIES)
        {
            batches.push_back(current);
            current                = {};
            current.header.msgType = VMXDECK_MSG_PEAK_BATCH;
        }

        const uint8_t idx = current.body.peakBatch.count++;
        current.body.peakBatch.entries[idx].kind   = key.first;
        current.body.peakBatch.entries[idx].handle = key.second;
        current.body.peakBatch.entries[idx].peak   = peak;
    }

    if (current.body.peakBatch.count > 0U)
    {
        batches.push_back(current);
    }

    return batches;
}

vmxDeckStatus_t
VmxBridge::executeCommand
(
    const vmxDeckMessage_t &cmd
)
{
    switch (cmd.header.msgType)
    {
        case VMXDECK_MSG_SET_DEVICE_VOLUME:
        {
            std::shared_ptr<vmx::AudioDevice> pDev;
            {
                const std::scoped_lock lock(m_mutex);
                const auto             it =
                    m_devicesByHandle.find(cmd.body.setVolume.handle);
                if (it != m_devicesByHandle.end())
                {
                    pDev = it->second.pWeakDevice.lock();
                }
            }
            if (!pDev)
            {
                return VMXDECK_STATUS_ERR_NOT_FOUND;
            }
            return pDev->changeVolume(
                       vmxDeckUq115ToFloat(cmd.body.setVolume.volume)
                   )
                       ? VMXDECK_STATUS_OK
                       : VMXDECK_STATUS_ERR_BACKEND_FAILED;
        }

        case VMXDECK_MSG_SET_DEVICE_MUTE:
        {
            std::shared_ptr<vmx::AudioDevice> pDev;
            {
                const std::scoped_lock lock(m_mutex);
                const auto it = m_devicesByHandle.find(cmd.body.setMute.handle);
                if (it != m_devicesByHandle.end())
                {
                    pDev = it->second.pWeakDevice.lock();
                }
            }
            if (!pDev)
            {
                return VMXDECK_STATUS_ERR_NOT_FOUND;
            }
            return pDev->changeMute(cmd.body.setMute.bIsMuted != 0U)
                       ? VMXDECK_STATUS_OK
                       : VMXDECK_STATUS_ERR_BACKEND_FAILED;
        }

        case VMXDECK_MSG_SET_SESSION_VOLUME:
        {
            std::shared_ptr<vmx::AudioSession> pSess;
            {
                const std::scoped_lock lock(m_mutex);
                const auto             it =
                    m_sessionsByHandle.find(cmd.body.setVolume.handle);
                if (it != m_sessionsByHandle.end())
                {
                    pSess = it->second.pWeakSession.lock();
                }
            }
            if (!pSess)
            {
                return VMXDECK_STATUS_ERR_NOT_FOUND;
            }
            if (!pSess->canControlVolume())
            {
                return VMXDECK_STATUS_ERR_UNSUPPORTED;
            }
            return pSess->changeVolume(
                       vmxDeckUq115ToFloat(cmd.body.setVolume.volume)
                   )
                       ? VMXDECK_STATUS_OK
                       : VMXDECK_STATUS_ERR_BACKEND_FAILED;
        }

        case VMXDECK_MSG_SET_SESSION_MUTE:
        {
            std::shared_ptr<vmx::AudioSession> pSess;
            {
                const std::scoped_lock lock(m_mutex);
                const auto             it =
                    m_sessionsByHandle.find(cmd.body.setMute.handle);
                if (it != m_sessionsByHandle.end())
                {
                    pSess = it->second.pWeakSession.lock();
                }
            }
            if (!pSess)
            {
                return VMXDECK_STATUS_ERR_NOT_FOUND;
            }
            if (!pSess->canControlVolume())
            {
                return VMXDECK_STATUS_ERR_UNSUPPORTED;
            }
            return pSess->changeMute(cmd.body.setMute.bIsMuted != 0U)
                       ? VMXDECK_STATUS_OK
                       : VMXDECK_STATUS_ERR_BACKEND_FAILED;
        }

        case VMXDECK_MSG_SET_PEAK_PERIOD:
        {
            if (!m_pHost)
            {
                return VMXDECK_STATUS_ERR_BACKEND_FAILED;
            }
            setActivePeakSamplingPeriod(
                std::chrono::milliseconds(cmd.body.setPeakPeriod.periodMs)
            );
            return VMXDECK_STATUS_OK;
        }

        default: return VMXDECK_STATUS_ERR_UNKNOWN_MSG;
    }
}

/* ==== Private Function Implementations ==================================== */

void
VmxBridge::finishEmit()
{
    --emitDepthOnThread;
    // Notify while holding the lock: once setEventCallback() sees the count
    // drop, its caller may destroy this bridge, condition variable included.
    const std::scoped_lock lock(m_cbMutex);
    --m_cbInFlight;
    m_cbIdleCv.notify_all();
}

uint16_t
VmxBridge::allocateHandleLocked()
{
    for (uint32_t attempts = 0U; attempts < 65535U; ++attempts)
    {
        const uint16_t candidate = m_nextHandle++;
        if (m_nextHandle == VMXDECK_INVALID_HANDLE)
        {
            m_nextHandle = 1U;
        }
        if ((candidate != VMXDECK_INVALID_HANDLE) &&
            !m_devicesByHandle.contains(candidate) &&
            !m_sessionsByHandle.contains(candidate))
        {
            return candidate;
        }
    }
    return VMXDECK_INVALID_HANDLE;
}

void
VmxBridge::emitEvent
(
    const vmxDeckMessage_t &msg
)
{
    EventCallback cb;
    {
        const std::scoped_lock lock(m_cbMutex);
        if (!m_eventCallback)
        {
            return;
        }
        cb = m_eventCallback;
        ++m_cbInFlight;
    }

    // Run the callback without holding m_cbMutex, but keep it counted so
    // setEventCallback() can wait for it to finish.
    ++emitDepthOnThread;
    try
    {
        cb(msg);
    }
    catch (...)
    {
        finishEmit();
        throw;
    }
    finishEmit();
}

void
VmxBridge::onDeviceAdded
(
    const std::string              &deviceId,
    std::weak_ptr<vmx::AudioDevice> pWeakDevice
)
{
    const auto pDev = pWeakDevice.lock();
    if (!pDev)
    {
        return;
    }

    // Read initial properties outside m_mutex to preserve lock ordering.
    const std::string    name       = pDev->getName();
    const uint8_t        state      = toWireDeviceState(pDev->getState());
    const uint8_t        bIsDefault = pDev->isDefault() ? 1U : 0U;
    const vmxDeckUq115_t volume     = vmxDeckUq115FromFloat(pDev->getVolume());
    const uint8_t        bIsMuted   = pDev->isMuted() ? 1U : 0U;

    uint16_t                        deviceHandle = VMXDECK_INVALID_HANDLE;
    std::shared_ptr<DeviceObserver> pDevObs;
    vmxDeckMessage_t                addedMsg{};

    {
        const std::scoped_lock lock(m_mutex);
        if (!m_bStarted || m_deviceIdToHandle.contains(deviceId))
        {
            return;
        }

        deviceHandle = allocateHandleLocked();
        if (deviceHandle == VMXDECK_INVALID_HANDLE)
        {
            return;
        }

        pDevObs =
            std::make_shared<DeviceObserver>(m_pLink, deviceHandle, deviceId);

        DeviceRecord rec;
        rec.handle      = deviceHandle;
        rec.id          = deviceId;
        rec.pWeakDevice = std::move(pWeakDevice);
        rec.pObserver   = pDevObs;
        rec.name        = name;
        rec.state       = state;
        rec.bIsDefault  = bIsDefault;
        rec.volume      = volume;
        rec.bIsMuted    = bIsMuted;

        addedMsg = makeDeviceAddedMsg(rec);
        m_devicesByHandle.emplace(deviceHandle, std::move(rec));
        m_deviceIdToHandle.emplace(deviceId, deviceHandle);
    }

    emitEvent(addedMsg);

    pDev->addObserver(pDevObs, false);

    const auto sessions = pDev->getSessions();
    for (const auto &[sessionId, pWeakSession] : sessions)
    {
        onSessionAdded(deviceHandle, deviceId, sessionId, pWeakSession);
    }
}

void
VmxBridge::onDeviceRemoved
(
    const std::string &deviceId
)
{
    uint16_t                        deviceHandle = VMXDECK_INVALID_HANDLE;
    std::weak_ptr<vmx::AudioDevice> pWeakDev;
    std::shared_ptr<DeviceObserver> pDevObs;
    std::vector<uint16_t>           removedSessionHandles;
    std::vector<std::pair<
        std::weak_ptr<vmx::AudioSession>, std::shared_ptr<SessionObserver>>>
        sessObservers;

    {
        const std::scoped_lock lock(m_mutex);
        const auto             idIt = m_deviceIdToHandle.find(deviceId);
        if (idIt == m_deviceIdToHandle.end())
        {
            return;
        }

        deviceHandle = idIt->second;
        m_deviceIdToHandle.erase(idIt);

        const auto devIt = m_devicesByHandle.find(deviceHandle);
        if (devIt != m_devicesByHandle.end())
        {
            pWeakDev = devIt->second.pWeakDevice;
            pDevObs  = std::move(devIt->second.pObserver);
            m_devicesByHandle.erase(devIt);
        }

        m_dirtyPeaks.erase(
            {static_cast<uint8_t>(VMXDECK_PEAK_TARGET_DEVICE), deviceHandle}
        );

        // Cascade removal of all child sessions belonging to this device.
        for (auto it = m_sessionsByHandle.begin();
             it != m_sessionsByHandle.end();)
        {
            if (it->second.deviceHandle == deviceHandle)
            {
                const uint16_t sessHandle = it->first;
                removedSessionHandles.push_back(sessHandle);
                m_sessionKeyToHandle.erase(
                    {deviceHandle, it->second.sessionId}
                );
                m_dirtyPeaks.erase(
                    {static_cast<uint8_t>(VMXDECK_PEAK_TARGET_SESSION),
                     sessHandle}
                );
                sessObservers.emplace_back(
                    it->second.pWeakSession, std::move(it->second.pObserver)
                );
                it = m_sessionsByHandle.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    if (const auto pDev = pWeakDev.lock(); pDev && pDevObs)
    {
        pDev->removeObserver(pDevObs);
    }
    for (auto &[pWeakSess, pObs] : sessObservers)
    {
        if (const auto pSess = pWeakSess.lock(); pSess && pObs)
        {
            pSess->removeObserver(pObs);
        }
    }

    for (const uint16_t sessHandle : removedSessionHandles)
    {
        vmxDeckMessage_t msg{};
        msg.header.msgType                    = VMXDECK_MSG_SESSION_REMOVED;
        msg.body.sessionRemoved.sessionHandle = sessHandle;
        emitEvent(msg);
    }

    vmxDeckMessage_t devMsg{};
    devMsg.header.msgType                  = VMXDECK_MSG_DEVICE_REMOVED;
    devMsg.body.deviceRemoved.deviceHandle = deviceHandle;
    emitEvent(devMsg);
}

void
VmxBridge::onDeviceNameChanged
(
    uint16_t           deviceHandle,
    const std::string &name
)
{
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.name == name))
        {
            return;
        }
        it->second.name                     = name;
        msg.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_NAME;
        vmxDeckCopyName(
            msg.body.deviceUpdated.name, &msg.body.deviceUpdated.nameLen,
            name.data(), name.size()
        );
    }
    emitEvent(msg);
}

void
VmxBridge::onDeviceStateChanged
(
    uint16_t                deviceHandle,
    vmx::AudioDevice::State state
)
{
    const uint8_t    wireState = toWireDeviceState(state);
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.state == wireState))
        {
            return;
        }
        it->second.state                    = wireState;
        msg.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_STATE;
        msg.body.deviceUpdated.state        = wireState;
    }
    emitEvent(msg);
}

void
VmxBridge::onDeviceDefaultChanged
(
    uint16_t deviceHandle,
    bool     bIsDefault
)
{
    const uint8_t    wireDefault = bIsDefault ? 1U : 0U;
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) ||
            (it->second.bIsDefault == wireDefault))
        {
            return;
        }
        it->second.bIsDefault               = wireDefault;
        msg.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_DEFAULT;
        msg.body.deviceUpdated.bIsDefault   = wireDefault;
    }
    emitEvent(msg);
}

void
VmxBridge::onDeviceVolumeChanged
(
    uint16_t deviceHandle,
    float    volume
)
{
    const vmxDeckUq115_t wireVol = vmxDeckUq115FromFloat(volume);
    vmxDeckMessage_t     msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.volume == wireVol))
        {
            return;
        }
        it->second.volume                   = wireVol;
        msg.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_VOLUME;
        msg.body.deviceUpdated.volume       = wireVol;
    }
    emitEvent(msg);
}

void
VmxBridge::onDeviceMuteChanged
(
    uint16_t deviceHandle,
    bool     bIsMuted
)
{
    const uint8_t    wireMuted = bIsMuted ? 1U : 0U;
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) ||
            (it->second.bIsMuted == wireMuted))
        {
            return;
        }
        it->second.bIsMuted                 = wireMuted;
        msg.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_MUTE;
        msg.body.deviceUpdated.bIsMuted     = wireMuted;
    }
    emitEvent(msg);
}

void
VmxBridge::onDevicePeakSample
(
    uint16_t deviceHandle,
    float    peak
)
{
    const vmxDeckUq115_t   wirePeak = vmxDeckUq115FromFloat(peak);
    const std::scoped_lock lock(m_mutex);
    const auto             it = m_devicesByHandle.find(deviceHandle);
    if (it == m_devicesByHandle.end())
    {
        return;
    }
    if ((it->second.lastPeak != wirePeak) || (wirePeak > 0U))
    {
        it->second.lastPeak          = wirePeak;
        m_dirtyPeaks[{static_cast<uint8_t>(VMXDECK_PEAK_TARGET_DEVICE),
                      deviceHandle}] = wirePeak;
    }
}

void
VmxBridge::onSessionAdded
(
    uint16_t                         deviceHandle,
    const std::string               &deviceId,
    const std::string               &sessionId,
    std::weak_ptr<vmx::AudioSession> pWeakSession
)
{
    const auto pSess = pWeakSession.lock();
    if (!pSess)
    {
        return;
    }

    const uint32_t    pid   = pSess->getProcessId();
    const std::string name  = pSess->getName();
    const uint8_t     state = toWireSessionState(pSess->getState());
    const uint8_t     capability =
        toWireControlCapability(pSess->getControlCapability());
    const uint8_t        bIsSystemSounds = pSess->isSystemSounds() ? 1U : 0U;
    const vmxDeckUq115_t volume   = vmxDeckUq115FromFloat(pSess->getVolume());
    const uint8_t        bIsMuted = pSess->isMuted() ? 1U : 0U;

    uint16_t                         sessionHandle = VMXDECK_INVALID_HANDLE;
    std::shared_ptr<SessionObserver> pSessObs;
    vmxDeckMessage_t                 addedMsg{};

    {
        const std::scoped_lock lock(m_mutex);
        const auto             key = std::make_pair(deviceHandle, sessionId);
        if (!m_bStarted || !m_devicesByHandle.contains(deviceHandle) ||
            m_sessionKeyToHandle.contains(key))
        {
            return;
        }

        sessionHandle = allocateHandleLocked();
        if (sessionHandle == VMXDECK_INVALID_HANDLE)
        {
            return;
        }

        pSessObs = std::make_shared<SessionObserver>(m_pLink, sessionHandle);

        SessionRecord rec;
        rec.handle            = sessionHandle;
        rec.deviceHandle      = deviceHandle;
        rec.deviceId          = deviceId;
        rec.sessionId         = sessionId;
        rec.pWeakSession      = std::move(pWeakSession);
        rec.pObserver         = pSessObs;
        rec.processId         = pid;
        rec.name              = name;
        rec.state             = state;
        rec.controlCapability = capability;
        rec.bIsSystemSounds   = bIsSystemSounds;
        rec.volume            = volume;
        rec.bIsMuted          = bIsMuted;

        addedMsg = makeSessionAddedMsg(rec);
        m_sessionsByHandle.emplace(sessionHandle, std::move(rec));
        m_sessionKeyToHandle.emplace(key, sessionHandle);
    }

    emitEvent(addedMsg);
    pSess->addObserver(pSessObs, false);
}

void
VmxBridge::onSessionRemoved
(
    uint16_t           deviceHandle,
    const std::string &sessionId
)
{
    uint16_t                         sessionHandle = VMXDECK_INVALID_HANDLE;
    std::weak_ptr<vmx::AudioSession> pWeakSess;
    std::shared_ptr<SessionObserver> pSessObs;

    {
        const std::scoped_lock lock(m_mutex);
        const auto keyIt = m_sessionKeyToHandle.find({deviceHandle, sessionId});
        if (keyIt == m_sessionKeyToHandle.end())
        {
            return;
        }

        sessionHandle = keyIt->second;
        m_sessionKeyToHandle.erase(keyIt);

        const auto sessIt = m_sessionsByHandle.find(sessionHandle);
        if (sessIt != m_sessionsByHandle.end())
        {
            pWeakSess = sessIt->second.pWeakSession;
            pSessObs  = std::move(sessIt->second.pObserver);
            m_sessionsByHandle.erase(sessIt);
        }

        m_dirtyPeaks.erase(
            {static_cast<uint8_t>(VMXDECK_PEAK_TARGET_SESSION), sessionHandle}
        );
    }

    if (const auto pSess = pWeakSess.lock(); pSess && pSessObs)
    {
        pSess->removeObserver(pSessObs);
    }

    vmxDeckMessage_t msg{};
    msg.header.msgType                    = VMXDECK_MSG_SESSION_REMOVED;
    msg.body.sessionRemoved.sessionHandle = sessionHandle;
    emitEvent(msg);
}

void
VmxBridge::onSessionNameChanged
(
    uint16_t           sessionHandle,
    const std::string &name
)
{
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.name == name))
        {
            return;
        }
        it->second.name                       = name;
        msg.header.msgType                    = VMXDECK_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VMXDECK_SESS_FIELD_NAME;
        vmxDeckCopyName(
            msg.body.sessionUpdated.name, &msg.body.sessionUpdated.nameLen,
            name.data(), name.size()
        );
    }
    emitEvent(msg);
}

void
VmxBridge::onSessionStateChanged
(
    uint16_t                 sessionHandle,
    vmx::AudioSession::State state
)
{
    const uint8_t    wireState = toWireSessionState(state);
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.state == wireState))
        {
            return;
        }
        it->second.state                      = wireState;
        msg.header.msgType                    = VMXDECK_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VMXDECK_SESS_FIELD_STATE;
        msg.body.sessionUpdated.state         = wireState;
    }
    emitEvent(msg);
}

void
VmxBridge::onSessionControlCapabilityChanged
(
    uint16_t                             sessionHandle,
    vmx::AudioSession::ControlCapability capability
)
{
    const uint8_t    wireCap = toWireControlCapability(capability);
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) ||
            (it->second.controlCapability == wireCap))
        {
            return;
        }
        it->second.controlCapability          = wireCap;
        msg.header.msgType                    = VMXDECK_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask =
            VMXDECK_SESS_FIELD_CONTROL_CAPABILITY;
        msg.body.sessionUpdated.controlCapability = wireCap;
    }
    emitEvent(msg);
}

void
VmxBridge::onSessionVolumeChanged
(
    uint16_t sessionHandle,
    float    volume
)
{
    const vmxDeckUq115_t wireVol = vmxDeckUq115FromFloat(volume);
    vmxDeckMessage_t     msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.volume == wireVol))
        {
            return;
        }
        it->second.volume                     = wireVol;
        msg.header.msgType                    = VMXDECK_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VMXDECK_SESS_FIELD_VOLUME;
        msg.body.sessionUpdated.volume        = wireVol;
    }
    emitEvent(msg);
}

void
VmxBridge::onSessionMuteChanged
(
    uint16_t sessionHandle,
    bool     bIsMuted
)
{
    const uint8_t    wireMuted = bIsMuted ? 1U : 0U;
    vmxDeckMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) ||
            (it->second.bIsMuted == wireMuted))
        {
            return;
        }
        it->second.bIsMuted                   = wireMuted;
        msg.header.msgType                    = VMXDECK_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VMXDECK_SESS_FIELD_MUTE;
        msg.body.sessionUpdated.bIsMuted      = wireMuted;
    }
    emitEvent(msg);
}

void
VmxBridge::onSessionPeakSample
(
    uint16_t sessionHandle,
    float    peak
)
{
    const vmxDeckUq115_t   wirePeak = vmxDeckUq115FromFloat(peak);
    const std::scoped_lock lock(m_mutex);
    const auto             it = m_sessionsByHandle.find(sessionHandle);
    if (it == m_sessionsByHandle.end())
    {
        return;
    }
    if ((it->second.lastPeak != wirePeak) || (wirePeak > 0U))
    {
        it->second.lastPeak           = wirePeak;
        m_dirtyPeaks[{static_cast<uint8_t>(VMXDECK_PEAK_TARGET_SESSION),
                      sessionHandle}] = wirePeak;
    }
}

uint8_t
VmxBridge::toWireDeviceState
(
    vmx::AudioDevice::State state
)
{
    switch (state)
    {
        case vmx::AudioDevice::State::Active:
            return static_cast<uint8_t>(VMXDECK_DEVICE_STATE_ACTIVE);
        case vmx::AudioDevice::State::Disabled:
            return static_cast<uint8_t>(VMXDECK_DEVICE_STATE_DISABLED);
        case vmx::AudioDevice::State::NotPresent:
            return static_cast<uint8_t>(VMXDECK_DEVICE_STATE_NOT_PRESENT);
        case vmx::AudioDevice::State::Unplugged:
            return static_cast<uint8_t>(VMXDECK_DEVICE_STATE_UNPLUGGED);
        case vmx::AudioDevice::State::Unknown:
        default: return static_cast<uint8_t>(VMXDECK_DEVICE_STATE_UNKNOWN);
    }
}

uint8_t
VmxBridge::toWireSessionState
(
    vmx::AudioSession::State state
)
{
    switch (state)
    {
        case vmx::AudioSession::State::Active:
            return static_cast<uint8_t>(VMXDECK_SESSION_STATE_ACTIVE);
        case vmx::AudioSession::State::Inactive:
            return static_cast<uint8_t>(VMXDECK_SESSION_STATE_INACTIVE);
        case vmx::AudioSession::State::Expired:
            return static_cast<uint8_t>(VMXDECK_SESSION_STATE_EXPIRED);
        case vmx::AudioSession::State::Unknown:
        default: return static_cast<uint8_t>(VMXDECK_SESSION_STATE_UNKNOWN);
    }
}

uint8_t
VmxBridge::toWireControlCapability
(
    vmx::AudioSession::ControlCapability capability
)
{
    switch (capability)
    {
        case vmx::AudioSession::ControlCapability::Full:
            return static_cast<uint8_t>(VMXDECK_CONTROL_FULL);
        case vmx::AudioSession::ControlCapability::PendingAuthorization:
            return static_cast<uint8_t>(VMXDECK_CONTROL_PENDING_AUTH);
        case vmx::AudioSession::ControlCapability::Unsupported:
        default: return static_cast<uint8_t>(VMXDECK_CONTROL_UNSUPPORTED);
    }
}

vmxDeckMessage_t
VmxBridge::makeDeviceAddedMsg
(
    const DeviceRecord &rec
)
{
    vmxDeckMessage_t msg{};
    msg.header.msgType                = VMXDECK_MSG_DEVICE_ADDED;
    msg.body.deviceAdded.deviceHandle = rec.handle;
    msg.body.deviceAdded.state        = rec.state;
    msg.body.deviceAdded.bIsDefault   = rec.bIsDefault;
    msg.body.deviceAdded.volume       = rec.volume;
    msg.body.deviceAdded.bIsMuted     = rec.bIsMuted;
    vmxDeckCopyName(
        msg.body.deviceAdded.name, &msg.body.deviceAdded.nameLen,
        rec.name.data(), rec.name.size()
    );
    return msg;
}

vmxDeckMessage_t
VmxBridge::makeSessionAddedMsg
(
    const SessionRecord &rec
)
{
    vmxDeckMessage_t msg{};
    msg.header.msgType                      = VMXDECK_MSG_SESSION_ADDED;
    msg.body.sessionAdded.sessionHandle     = rec.handle;
    msg.body.sessionAdded.deviceHandle      = rec.deviceHandle;
    msg.body.sessionAdded.processId         = rec.processId;
    msg.body.sessionAdded.state             = rec.state;
    msg.body.sessionAdded.controlCapability = rec.controlCapability;
    msg.body.sessionAdded.bIsSystemSounds   = rec.bIsSystemSounds;
    msg.body.sessionAdded.volume            = rec.volume;
    msg.body.sessionAdded.bIsMuted          = rec.bIsMuted;
    vmxDeckCopyName(
        msg.body.sessionAdded.name, &msg.body.sessionAdded.nameLen,
        rec.name.data(), rec.name.size()
    );
    return msg;
}

} // namespace vmxdeck::server
