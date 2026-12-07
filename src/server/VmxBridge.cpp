/**
 * @file VmxBridge.cpp
 * @brief `vso::server::VmxBridge` observer adapters, handle registry, delta
 *        generation, and command dispatch.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/server/VmxBridge.h>

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/wire_protocol/codec.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <utility>

namespace vso::server
{

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

class VmxBridge::MixerObserver final : public vmx::VolumeMixer::Observer
{
  public:
    explicit MixerObserver(VmxBridge *pOwner) : m_pOwner(pOwner)
    {
    }

    void
    onAudioDeviceAdded(const std::string              &audioDeviceId,
                       std::weak_ptr<vmx::AudioDevice> pAudioDevice) override
    {
        m_pOwner->onDeviceAdded(audioDeviceId, std::move(pAudioDevice));
    }

    void onAudioDeviceRemoved(const std::string &audioDeviceId) override
    {
        m_pOwner->onDeviceRemoved(audioDeviceId);
    }

  private:
    VmxBridge *m_pOwner;
};

class VmxBridge::DeviceObserver final : public vmx::AudioDevice::Observer
{
  public:
    DeviceObserver(VmxBridge *pOwner, uint16_t deviceHandle,
                   std::string deviceId)
        : m_pOwner(pOwner), m_deviceHandle(deviceHandle),
          m_deviceId(std::move(deviceId))
    {
    }

    void onNameChange(std::string name) override
    {
        m_pOwner->onDeviceNameChanged(m_deviceHandle, name);
    }

    void onIconPathChange(std::string /*iconPath*/) override
    {
    }

    void onStateChange(vmx::AudioDevice::State state) override
    {
        m_pOwner->onDeviceStateChanged(m_deviceHandle, state);
    }

    void onDefaultChange(bool bIsDefaultDevice) override
    {
        m_pOwner->onDeviceDefaultChanged(m_deviceHandle, bIsDefaultDevice);
    }

    void onVolumeChange(float volume) override
    {
        m_pOwner->onDeviceVolumeChanged(m_deviceHandle, volume);
    }

    void onMuteChange(bool bMuted) override
    {
        m_pOwner->onDeviceMuteChanged(m_deviceHandle, bMuted);
    }

    void onPeakSample(float peak) override
    {
        m_pOwner->onDevicePeakSample(m_deviceHandle, peak);
    }

    void
    onAudioSessionAdded(const std::string               &audioSessionId,
                        std::weak_ptr<vmx::AudioSession> pAudioSession) override
    {
        m_pOwner->onSessionAdded(m_deviceHandle, m_deviceId, audioSessionId,
                                 std::move(pAudioSession));
    }

    void onAudioSessionRemoved(const std::string &audioSessionId) override
    {
        m_pOwner->onSessionRemoved(m_deviceHandle, audioSessionId);
    }

  private:
    VmxBridge  *m_pOwner;
    uint16_t    m_deviceHandle;
    std::string m_deviceId;
};

class VmxBridge::SessionObserver final : public vmx::AudioSession::Observer
{
  public:
    SessionObserver(VmxBridge *pOwner, uint16_t sessionHandle)
        : m_pOwner(pOwner), m_sessionHandle(sessionHandle)
    {
    }

    void onNameChange(std::string name) override
    {
        m_pOwner->onSessionNameChanged(m_sessionHandle, name);
    }

    void onIconPathChange(std::string /*iconPath*/) override
    {
    }

    void onStateChange(vmx::AudioSession::State state) override
    {
        m_pOwner->onSessionStateChanged(m_sessionHandle, state);
    }

    void onVolumeChange(float volume) override
    {
        m_pOwner->onSessionVolumeChanged(m_sessionHandle, volume);
    }

    void onMuteChange(bool bMuted) override
    {
        m_pOwner->onSessionMuteChanged(m_sessionHandle, bMuted);
    }

    void onPeakSample(float peak) override
    {
        m_pOwner->onSessionPeakSample(m_sessionHandle, peak);
    }

    void onControlCapabilityChange(
        vmx::AudioSession::ControlCapability capability) override
    {
        m_pOwner->onSessionControlCapabilityChanged(m_sessionHandle,
                                                    capability);
    }

  private:
    VmxBridge *m_pOwner;
    uint16_t   m_sessionHandle;
};

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

VmxBridge::VmxBridge(std::shared_ptr<vmx::VolumeMixer> pMixer)
    : m_pMixer(std::move(pMixer))
{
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

void VmxBridge::setEventCallback(EventCallback callback)
{
    const std::scoped_lock lock(m_cbMutex);
    m_eventCallback = std::move(callback);
}

void VmxBridge::start()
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
        m_pMixerObserver = std::make_shared<MixerObserver>(this);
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

void VmxBridge::stop()
{
    std::shared_ptr<MixerObserver> pMixerObs;
    std::vector<std::pair<std::weak_ptr<vmx::AudioDevice>,
                          std::shared_ptr<DeviceObserver>>>
        devObservers;
    std::vector<std::pair<std::weak_ptr<vmx::AudioSession>,
                          std::shared_ptr<SessionObserver>>>
        sessObservers;

    {
        const std::scoped_lock lock(m_mutex);
        if (!m_bStarted)
        {
            return;
        }
        m_bStarted = false;
        pMixerObs  = std::move(m_pMixerObserver);

        for (auto &[handle, rec] : m_devicesByHandle)
        {
            devObservers.emplace_back(rec.pWeakDevice,
                                      std::move(rec.pObserver));
        }
        for (auto &[handle, rec] : m_sessionsByHandle)
        {
            sessObservers.emplace_back(rec.pWeakSession,
                                       std::move(rec.pObserver));
        }

        m_devicesByHandle.clear();
        m_deviceIdToHandle.clear();
        m_sessionsByHandle.clear();
        m_sessionKeyToHandle.clear();
        m_dirtyPeaks.clear();
    }

    if (m_pMixer)
    {
        m_pMixer->setPeakSamplingPeriod(std::chrono::milliseconds(0));
        if (pMixerObs)
        {
            m_pMixer->removeObserver(pMixerObs);
        }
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
}

void VmxBridge::setActivePeakSamplingPeriod(std::chrono::milliseconds period)
{
    if (m_pMixer)
    {
        m_pMixer->setPeakSamplingPeriod(period);
    }
}

std::vector<vsoMessage_t> VmxBridge::buildSnapshot(uint32_t snapshotId) const
{
    const std::scoped_lock lock(m_mutex);

    std::vector<vsoMessage_t> msgs;
    msgs.reserve(2U + m_devicesByHandle.size() + m_sessionsByHandle.size());

    vsoMessage_t begin{};
    begin.header.msgType                = VSO_MSG_SNAPSHOT_BEGIN;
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

    vsoMessage_t end{};
    end.header.msgType              = VSO_MSG_SNAPSHOT_END;
    end.body.snapshotEnd.snapshotId = snapshotId;
    msgs.push_back(end);

    return msgs;
}

std::vector<vsoMessage_t> VmxBridge::drainPeakBatches()
{
    std::map<std::pair<uint8_t, uint16_t>, vsoUq115_t> pending;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_dirtyPeaks.empty())
        {
            return {};
        }
        pending.swap(m_dirtyPeaks);
    }

    std::vector<vsoMessage_t> batches;
    vsoMessage_t              current{};
    current.header.msgType = VSO_MSG_PEAK_BATCH;

    for (const auto &[key, peak] : pending)
    {
        if (current.body.peakBatch.count == VSO_MAX_PEAK_BATCH_ENTRIES)
        {
            batches.push_back(current);
            current                = {};
            current.header.msgType = VSO_MSG_PEAK_BATCH;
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

vsoStatus_t VmxBridge::executeCommand(const vsoMessage_t &cmd)
{
    switch (cmd.header.msgType)
    {
        case VSO_MSG_SET_DEVICE_VOLUME:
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
                return VSO_STATUS_ERR_NOT_FOUND;
            }
            return pDev->changeVolume(
                       vsoUq115ToFloat(cmd.body.setVolume.volume))
                       ? VSO_STATUS_OK
                       : VSO_STATUS_ERR_BACKEND_FAILED;
        }

        case VSO_MSG_SET_DEVICE_MUTE:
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
                return VSO_STATUS_ERR_NOT_FOUND;
            }
            return pDev->changeMute(cmd.body.setMute.bIsMuted != 0U)
                       ? VSO_STATUS_OK
                       : VSO_STATUS_ERR_BACKEND_FAILED;
        }

        case VSO_MSG_SET_SESSION_VOLUME:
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
                return VSO_STATUS_ERR_NOT_FOUND;
            }
            if (!pSess->canControlVolume())
            {
                return VSO_STATUS_ERR_UNSUPPORTED;
            }
            return pSess->changeVolume(
                       vsoUq115ToFloat(cmd.body.setVolume.volume))
                       ? VSO_STATUS_OK
                       : VSO_STATUS_ERR_BACKEND_FAILED;
        }

        case VSO_MSG_SET_SESSION_MUTE:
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
                return VSO_STATUS_ERR_NOT_FOUND;
            }
            if (!pSess->canControlVolume())
            {
                return VSO_STATUS_ERR_UNSUPPORTED;
            }
            return pSess->changeMute(cmd.body.setMute.bIsMuted != 0U)
                       ? VSO_STATUS_OK
                       : VSO_STATUS_ERR_BACKEND_FAILED;
        }

        case VSO_MSG_SET_PEAK_PERIOD:
        {
            if (!m_pMixer)
            {
                return VSO_STATUS_ERR_BACKEND_FAILED;
            }
            m_pMixer->setPeakSamplingPeriod(
                std::chrono::milliseconds(cmd.body.setPeakPeriod.periodMs));
            return VSO_STATUS_OK;
        }

        default: return VSO_STATUS_ERR_UNKNOWN_MSG;
    }
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

uint16_t VmxBridge::allocateHandleLocked()
{
    for (uint32_t attempts = 0U; attempts < 65535U; ++attempts)
    {
        const uint16_t candidate = m_nextHandle++;
        if (m_nextHandle == VSO_INVALID_HANDLE)
        {
            m_nextHandle = 1U;
        }
        if ((candidate != VSO_INVALID_HANDLE) &&
            !m_devicesByHandle.contains(candidate) &&
            !m_sessionsByHandle.contains(candidate))
        {
            return candidate;
        }
    }
    return VSO_INVALID_HANDLE;
}

void VmxBridge::emitEvent(const vsoMessage_t &msg)
{
    EventCallback cb;
    {
        const std::scoped_lock lock(m_cbMutex);
        cb = m_eventCallback;
    }
    if (cb)
    {
        cb(msg);
    }
}

void VmxBridge::onDeviceAdded(const std::string              &deviceId,
                              std::weak_ptr<vmx::AudioDevice> pWeakDevice)
{
    const auto pDev = pWeakDevice.lock();
    if (!pDev)
    {
        return;
    }

    // Read initial properties outside m_mutex to preserve lock ordering.
    const std::string name       = pDev->getName();
    const uint8_t     state      = toWireDeviceState(pDev->getState());
    const uint8_t     bIsDefault = pDev->isDefault() ? 1U : 0U;
    const vsoUq115_t  volume     = vsoUq115FromFloat(pDev->getVolume());
    const uint8_t     bIsMuted   = pDev->isMuted() ? 1U : 0U;

    uint16_t                        deviceHandle = VSO_INVALID_HANDLE;
    std::shared_ptr<DeviceObserver> pDevObs;
    vsoMessage_t                    addedMsg{};

    {
        const std::scoped_lock lock(m_mutex);
        if (!m_bStarted || m_deviceIdToHandle.contains(deviceId))
        {
            return;
        }

        deviceHandle = allocateHandleLocked();
        if (deviceHandle == VSO_INVALID_HANDLE)
        {
            return;
        }

        pDevObs =
            std::make_shared<DeviceObserver>(this, deviceHandle, deviceId);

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

void VmxBridge::onDeviceRemoved(const std::string &deviceId)
{
    uint16_t                        deviceHandle = VSO_INVALID_HANDLE;
    std::weak_ptr<vmx::AudioDevice> pWeakDev;
    std::shared_ptr<DeviceObserver> pDevObs;
    std::vector<uint16_t>           removedSessionHandles;
    std::vector<std::pair<std::weak_ptr<vmx::AudioSession>,
                          std::shared_ptr<SessionObserver>>>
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
            {static_cast<uint8_t>(VSO_PEAK_TARGET_DEVICE), deviceHandle});

        // Cascade removal of all child sessions belonging to this device.
        for (auto it = m_sessionsByHandle.begin();
             it != m_sessionsByHandle.end();)
        {
            if (it->second.deviceHandle == deviceHandle)
            {
                const uint16_t sessHandle = it->first;
                removedSessionHandles.push_back(sessHandle);
                m_sessionKeyToHandle.erase(
                    {deviceHandle, it->second.sessionId});
                m_dirtyPeaks.erase(
                    {static_cast<uint8_t>(VSO_PEAK_TARGET_SESSION),
                     sessHandle});
                sessObservers.emplace_back(it->second.pWeakSession,
                                           std::move(it->second.pObserver));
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
        vsoMessage_t msg{};
        msg.header.msgType                    = VSO_MSG_SESSION_REMOVED;
        msg.body.sessionRemoved.sessionHandle = sessHandle;
        emitEvent(msg);
    }

    vsoMessage_t devMsg{};
    devMsg.header.msgType                  = VSO_MSG_DEVICE_REMOVED;
    devMsg.body.deviceRemoved.deviceHandle = deviceHandle;
    emitEvent(devMsg);
}

void VmxBridge::onDeviceNameChanged(uint16_t           deviceHandle,
                                    const std::string &name)
{
    vsoMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.name == name))
        {
            return;
        }
        it->second.name                     = name;
        msg.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VSO_DEV_FIELD_NAME;
        vsoCopyName(msg.body.deviceUpdated.name,
                    &msg.body.deviceUpdated.nameLen, name.data(), name.size());
    }
    emitEvent(msg);
}

void VmxBridge::onDeviceStateChanged(uint16_t                deviceHandle,
                                     vmx::AudioDevice::State state)
{
    const uint8_t wireState = toWireDeviceState(state);
    vsoMessage_t  msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.state == wireState))
        {
            return;
        }
        it->second.state                    = wireState;
        msg.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VSO_DEV_FIELD_STATE;
        msg.body.deviceUpdated.state        = wireState;
    }
    emitEvent(msg);
}

void VmxBridge::onDeviceDefaultChanged(uint16_t deviceHandle, bool bIsDefault)
{
    const uint8_t wireDefault = bIsDefault ? 1U : 0U;
    vsoMessage_t  msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) ||
            (it->second.bIsDefault == wireDefault))
        {
            return;
        }
        it->second.bIsDefault               = wireDefault;
        msg.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VSO_DEV_FIELD_DEFAULT;
        msg.body.deviceUpdated.bIsDefault   = wireDefault;
    }
    emitEvent(msg);
}

void VmxBridge::onDeviceVolumeChanged(uint16_t deviceHandle, float volume)
{
    const vsoUq115_t wireVol = vsoUq115FromFloat(volume);
    vsoMessage_t     msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.volume == wireVol))
        {
            return;
        }
        it->second.volume                   = wireVol;
        msg.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VSO_DEV_FIELD_VOLUME;
        msg.body.deviceUpdated.volume       = wireVol;
    }
    emitEvent(msg);
}

void VmxBridge::onDeviceMuteChanged(uint16_t deviceHandle, bool bIsMuted)
{
    const uint8_t wireMuted = bIsMuted ? 1U : 0U;
    vsoMessage_t  msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) ||
            (it->second.bIsMuted == wireMuted))
        {
            return;
        }
        it->second.bIsMuted                 = wireMuted;
        msg.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
        msg.body.deviceUpdated.deviceHandle = deviceHandle;
        msg.body.deviceUpdated.fieldMask    = VSO_DEV_FIELD_MUTE;
        msg.body.deviceUpdated.bIsMuted     = wireMuted;
    }
    emitEvent(msg);
}

void VmxBridge::onDevicePeakSample(uint16_t deviceHandle, float peak)
{
    const vsoUq115_t       wirePeak = vsoUq115FromFloat(peak);
    const std::scoped_lock lock(m_mutex);
    const auto             it = m_devicesByHandle.find(deviceHandle);
    if (it == m_devicesByHandle.end())
    {
        return;
    }
    if ((it->second.lastPeak != wirePeak) || (wirePeak > 0U))
    {
        it->second.lastPeak          = wirePeak;
        m_dirtyPeaks[{static_cast<uint8_t>(VSO_PEAK_TARGET_DEVICE),
                      deviceHandle}] = wirePeak;
    }
}

void VmxBridge::onSessionAdded(uint16_t                         deviceHandle,
                               const std::string               &deviceId,
                               const std::string               &sessionId,
                               std::weak_ptr<vmx::AudioSession> pWeakSession)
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
    const uint8_t    bIsSystemSounds = pSess->isSystemSounds() ? 1U : 0U;
    const vsoUq115_t volume          = vsoUq115FromFloat(pSess->getVolume());
    const uint8_t    bIsMuted        = pSess->isMuted() ? 1U : 0U;

    uint16_t                         sessionHandle = VSO_INVALID_HANDLE;
    std::shared_ptr<SessionObserver> pSessObs;
    vsoMessage_t                     addedMsg{};

    {
        const std::scoped_lock lock(m_mutex);
        const auto             key = std::make_pair(deviceHandle, sessionId);
        if (!m_bStarted || !m_devicesByHandle.contains(deviceHandle) ||
            m_sessionKeyToHandle.contains(key))
        {
            return;
        }

        sessionHandle = allocateHandleLocked();
        if (sessionHandle == VSO_INVALID_HANDLE)
        {
            return;
        }

        pSessObs = std::make_shared<SessionObserver>(this, sessionHandle);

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

void VmxBridge::onSessionRemoved(uint16_t           deviceHandle,
                                 const std::string &sessionId)
{
    uint16_t                         sessionHandle = VSO_INVALID_HANDLE;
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
            {static_cast<uint8_t>(VSO_PEAK_TARGET_SESSION), sessionHandle});
    }

    if (const auto pSess = pWeakSess.lock(); pSess && pSessObs)
    {
        pSess->removeObserver(pSessObs);
    }

    vsoMessage_t msg{};
    msg.header.msgType                    = VSO_MSG_SESSION_REMOVED;
    msg.body.sessionRemoved.sessionHandle = sessionHandle;
    emitEvent(msg);
}

void VmxBridge::onSessionNameChanged(uint16_t           sessionHandle,
                                     const std::string &name)
{
    vsoMessage_t msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.name == name))
        {
            return;
        }
        it->second.name                       = name;
        msg.header.msgType                    = VSO_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VSO_SESS_FIELD_NAME;
        vsoCopyName(msg.body.sessionUpdated.name,
                    &msg.body.sessionUpdated.nameLen, name.data(), name.size());
    }
    emitEvent(msg);
}

void VmxBridge::onSessionStateChanged(uint16_t                 sessionHandle,
                                      vmx::AudioSession::State state)
{
    const uint8_t wireState = toWireSessionState(state);
    vsoMessage_t  msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.state == wireState))
        {
            return;
        }
        it->second.state                      = wireState;
        msg.header.msgType                    = VSO_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VSO_SESS_FIELD_STATE;
        msg.body.sessionUpdated.state         = wireState;
    }
    emitEvent(msg);
}

void VmxBridge::onSessionControlCapabilityChanged(
    uint16_t sessionHandle, vmx::AudioSession::ControlCapability capability)
{
    const uint8_t wireCap = toWireControlCapability(capability);
    vsoMessage_t  msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) ||
            (it->second.controlCapability == wireCap))
        {
            return;
        }
        it->second.controlCapability          = wireCap;
        msg.header.msgType                    = VSO_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask = VSO_SESS_FIELD_CONTROL_CAPABILITY;
        msg.body.sessionUpdated.controlCapability = wireCap;
    }
    emitEvent(msg);
}

void VmxBridge::onSessionVolumeChanged(uint16_t sessionHandle, float volume)
{
    const vsoUq115_t wireVol = vsoUq115FromFloat(volume);
    vsoMessage_t     msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.volume == wireVol))
        {
            return;
        }
        it->second.volume                     = wireVol;
        msg.header.msgType                    = VSO_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VSO_SESS_FIELD_VOLUME;
        msg.body.sessionUpdated.volume        = wireVol;
    }
    emitEvent(msg);
}

void VmxBridge::onSessionMuteChanged(uint16_t sessionHandle, bool bIsMuted)
{
    const uint8_t wireMuted = bIsMuted ? 1U : 0U;
    vsoMessage_t  msg{};
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) ||
            (it->second.bIsMuted == wireMuted))
        {
            return;
        }
        it->second.bIsMuted                   = wireMuted;
        msg.header.msgType                    = VSO_MSG_SESSION_UPDATED;
        msg.body.sessionUpdated.sessionHandle = sessionHandle;
        msg.body.sessionUpdated.fieldMask     = VSO_SESS_FIELD_MUTE;
        msg.body.sessionUpdated.bIsMuted      = wireMuted;
    }
    emitEvent(msg);
}

void VmxBridge::onSessionPeakSample(uint16_t sessionHandle, float peak)
{
    const vsoUq115_t       wirePeak = vsoUq115FromFloat(peak);
    const std::scoped_lock lock(m_mutex);
    const auto             it = m_sessionsByHandle.find(sessionHandle);
    if (it == m_sessionsByHandle.end())
    {
        return;
    }
    if ((it->second.lastPeak != wirePeak) || (wirePeak > 0U))
    {
        it->second.lastPeak           = wirePeak;
        m_dirtyPeaks[{static_cast<uint8_t>(VSO_PEAK_TARGET_SESSION),
                      sessionHandle}] = wirePeak;
    }
}

uint8_t VmxBridge::toWireDeviceState(vmx::AudioDevice::State state)
{
    switch (state)
    {
        case vmx::AudioDevice::State::Active:
            return static_cast<uint8_t>(VSO_DEVICE_STATE_ACTIVE);
        case vmx::AudioDevice::State::Disabled:
            return static_cast<uint8_t>(VSO_DEVICE_STATE_DISABLED);
        case vmx::AudioDevice::State::NotPresent:
            return static_cast<uint8_t>(VSO_DEVICE_STATE_NOT_PRESENT);
        case vmx::AudioDevice::State::Unplugged:
            return static_cast<uint8_t>(VSO_DEVICE_STATE_UNPLUGGED);
        case vmx::AudioDevice::State::Unknown:
        default: return static_cast<uint8_t>(VSO_DEVICE_STATE_UNKNOWN);
    }
}

uint8_t VmxBridge::toWireSessionState(vmx::AudioSession::State state)
{
    switch (state)
    {
        case vmx::AudioSession::State::Active:
            return static_cast<uint8_t>(VSO_SESSION_STATE_ACTIVE);
        case vmx::AudioSession::State::Inactive:
            return static_cast<uint8_t>(VSO_SESSION_STATE_INACTIVE);
        case vmx::AudioSession::State::Expired:
            return static_cast<uint8_t>(VSO_SESSION_STATE_EXPIRED);
        case vmx::AudioSession::State::Unknown:
        default: return static_cast<uint8_t>(VSO_SESSION_STATE_UNKNOWN);
    }
}

uint8_t VmxBridge::toWireControlCapability(
    vmx::AudioSession::ControlCapability capability)
{
    switch (capability)
    {
        case vmx::AudioSession::ControlCapability::Full:
            return static_cast<uint8_t>(VSO_CONTROL_FULL);
        case vmx::AudioSession::ControlCapability::PendingAuthorization:
            return static_cast<uint8_t>(VSO_CONTROL_PENDING_AUTH);
        case vmx::AudioSession::ControlCapability::Unsupported:
        default: return static_cast<uint8_t>(VSO_CONTROL_UNSUPPORTED);
    }
}

vsoMessage_t VmxBridge::makeDeviceAddedMsg(const DeviceRecord &rec)
{
    vsoMessage_t msg{};
    msg.header.msgType                = VSO_MSG_DEVICE_ADDED;
    msg.body.deviceAdded.deviceHandle = rec.handle;
    msg.body.deviceAdded.state        = rec.state;
    msg.body.deviceAdded.bIsDefault   = rec.bIsDefault;
    msg.body.deviceAdded.volume       = rec.volume;
    msg.body.deviceAdded.bIsMuted     = rec.bIsMuted;
    vsoCopyName(msg.body.deviceAdded.name, &msg.body.deviceAdded.nameLen,
                rec.name.data(), rec.name.size());
    return msg;
}

vsoMessage_t VmxBridge::makeSessionAddedMsg(const SessionRecord &rec)
{
    vsoMessage_t msg{};
    msg.header.msgType                      = VSO_MSG_SESSION_ADDED;
    msg.body.sessionAdded.sessionHandle     = rec.handle;
    msg.body.sessionAdded.deviceHandle      = rec.deviceHandle;
    msg.body.sessionAdded.processId         = rec.processId;
    msg.body.sessionAdded.state             = rec.state;
    msg.body.sessionAdded.controlCapability = rec.controlCapability;
    msg.body.sessionAdded.bIsSystemSounds   = rec.bIsSystemSounds;
    msg.body.sessionAdded.volume            = rec.volume;
    msg.body.sessionAdded.bIsMuted          = rec.bIsMuted;
    vsoCopyName(msg.body.sessionAdded.name, &msg.body.sessionAdded.nameLen,
                rec.name.data(), rec.name.size());
    return msg;
}

} // namespace vso::server
