/**
 * @file VmxBridge.cpp
 * @brief `vso::server::VmxBridge` observer adapters, handle registry, delta generation, and command dispatch.
 */
#include <vso/server/VmxBridge.h>

#include <vso/wire_protocol/codec.h>

#include <algorithm>
#include <utility>

namespace vso::server
{

/* ==== VMX Observer Adapters ============================================== */

class VmxBridge::MixerObserver final : public vmx::VolumeMixer::Observer
{
public:
    explicit MixerObserver(VmxBridge *owner)
        : m_owner(owner)
    {
    }

    void onAudioDeviceAdded(
        const std::string              &audioDeviceId,
        std::weak_ptr<vmx::AudioDevice> pAudioDevice) override
    {
        m_owner->onDeviceAdded(audioDeviceId, std::move(pAudioDevice));
    }

    void onAudioDeviceRemoved(const std::string &audioDeviceId) override
    {
        m_owner->onDeviceRemoved(audioDeviceId);
    }

private:
    VmxBridge *m_owner;
};

class VmxBridge::DeviceObserver final : public vmx::AudioDevice::Observer
{
public:
    DeviceObserver(VmxBridge *owner, uint16_t deviceHandle, std::string deviceId)
        : m_owner(owner)
        , m_deviceHandle(deviceHandle)
        , m_deviceId(std::move(deviceId))
    {
    }

    void onNameChange(std::string name) override
    {
        m_owner->onDeviceNameChanged(m_deviceHandle, name);
    }

    void onIconPathChange(std::string /*iconPath*/) override {}

    void onStateChange(vmx::AudioDevice::State state) override
    {
        m_owner->onDeviceStateChanged(m_deviceHandle, state);
    }

    void onDefaultChange(bool bIsDefaultDevice) override
    {
        m_owner->onDeviceDefaultChanged(m_deviceHandle, bIsDefaultDevice);
    }

    void onVolumeChange(float volume) override
    {
        m_owner->onDeviceVolumeChanged(m_deviceHandle, volume);
    }

    void onMuteChange(bool bMuted) override
    {
        m_owner->onDeviceMuteChanged(m_deviceHandle, bMuted);
    }

    void onPeakSample(float peak) override
    {
        m_owner->onDevicePeakSample(m_deviceHandle, peak);
    }

    void onAudioSessionAdded(
        const std::string               &audioSessionId,
        std::weak_ptr<vmx::AudioSession> pAudioSession) override
    {
        m_owner->onSessionAdded(m_deviceHandle, m_deviceId, audioSessionId, std::move(pAudioSession));
    }

    void onAudioSessionRemoved(const std::string &audioSessionId) override
    {
        m_owner->onSessionRemoved(m_deviceHandle, audioSessionId);
    }

private:
    VmxBridge  *m_owner;
    uint16_t    m_deviceHandle;
    std::string m_deviceId;
};

class VmxBridge::SessionObserver final : public vmx::AudioSession::Observer
{
public:
    SessionObserver(VmxBridge *owner, uint16_t sessionHandle)
        : m_owner(owner)
        , m_sessionHandle(sessionHandle)
    {
    }

    void onNameChange(std::string name) override
    {
        m_owner->onSessionNameChanged(m_sessionHandle, name);
    }

    void onIconPathChange(std::string /*iconPath*/) override {}

    void onStateChange(vmx::AudioSession::State state) override
    {
        m_owner->onSessionStateChanged(m_sessionHandle, state);
    }

    void onVolumeChange(float volume) override
    {
        m_owner->onSessionVolumeChanged(m_sessionHandle, volume);
    }

    void onMuteChange(bool bMuted) override
    {
        m_owner->onSessionMuteChanged(m_sessionHandle, bMuted);
    }

    void onPeakSample(float peak) override
    {
        m_owner->onSessionPeakSample(m_sessionHandle, peak);
    }

    void onControlCapabilityChange(vmx::AudioSession::ControlCapability capability) override
    {
        m_owner->onSessionControlCapabilityChanged(m_sessionHandle, capability);
    }

private:
    VmxBridge *m_owner;
    uint16_t   m_sessionHandle;
};

/* ==== Lifecycle ========================================================== */

VmxBridge::VmxBridge(std::shared_ptr<vmx::VolumeMixer> mixer)
    : m_mixer(std::move(mixer))
{
}

VmxBridge::~VmxBridge()
{
    stop();
}

void
VmxBridge::setEventCallback(EventCallback callback)
{
    std::lock_guard<std::mutex> lock(m_cbMutex);
    m_eventCallback = std::move(callback);
}

void
VmxBridge::start()
{
    if (!m_mixer)
    {
        return;
    }

    std::shared_ptr<MixerObserver> mixerObs;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_started)
        {
            return;
        }
        m_started       = true;
        m_mixerObserver = std::make_shared<MixerObserver>(this);
        mixerObs        = m_mixerObserver;
    }

    // Attach observer first so no device arrivals are missed, then seed synchronously
    // so buildSnapshot() has immediate access to existing devices and sessions.
    m_mixer->addObserver(mixerObs, false);

    const auto devices = m_mixer->getDevices();
    for (const auto &[deviceId, weakDevice] : devices)
    {
        onDeviceAdded(deviceId, weakDevice);
    }
}

void
VmxBridge::stop()
{
    std::shared_ptr<MixerObserver>                                                      mixerObs;
    std::vector<std::pair<std::weak_ptr<vmx::AudioDevice>, std::shared_ptr<DeviceObserver>>>  devObservers;
    std::vector<std::pair<std::weak_ptr<vmx::AudioSession>, std::shared_ptr<SessionObserver>>> sessObservers;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_started)
        {
            return;
        }
        m_started = false;
        mixerObs  = std::move(m_mixerObserver);

        for (auto &[handle, rec] : m_devicesByHandle)
        {
            devObservers.emplace_back(rec.weakDevice, std::move(rec.observer));
        }
        for (auto &[handle, rec] : m_sessionsByHandle)
        {
            sessObservers.emplace_back(rec.weakSession, std::move(rec.observer));
        }

        m_devicesByHandle.clear();
        m_deviceIdToHandle.clear();
        m_sessionsByHandle.clear();
        m_sessionKeyToHandle.clear();
        m_dirtyPeaks.clear();
    }

    if (m_mixer)
    {
        m_mixer->setPeakSamplingPeriod(std::chrono::milliseconds(0));
        if (mixerObs)
        {
            m_mixer->removeObserver(mixerObs);
        }
    }

    for (auto &[weakDev, obs] : devObservers)
    {
        if (auto dev = weakDev.lock(); dev && obs)
        {
            dev->removeObserver(obs);
        }
    }

    for (auto &[weakSess, obs] : sessObservers)
    {
        if (auto sess = weakSess.lock(); sess && obs)
        {
            sess->removeObserver(obs);
        }
    }
}

void
VmxBridge::setActivePeakSamplingPeriod(std::chrono::milliseconds period)
{
    if (m_mixer)
    {
        m_mixer->setPeakSamplingPeriod(period);
    }
}

/* ==== Snapshots & Peak Batches =========================================== */

std::vector<vso_message_t>
VmxBridge::buildSnapshot(uint32_t snapshotId) const
{
    std::lock_guard<std::mutex> lock(m_mutex);

    std::vector<vso_message_t> msgs;
    msgs.reserve(2u + m_devicesByHandle.size() + m_sessionsByHandle.size());

    vso_message_t begin{};
    begin.header.msg_type               = VSO_MSG_SNAPSHOT_BEGIN;
    begin.body.snapshot_begin.snapshot_id   = snapshotId;
    begin.body.snapshot_begin.device_count  = static_cast<uint16_t>(m_devicesByHandle.size());
    begin.body.snapshot_begin.session_count = static_cast<uint16_t>(m_sessionsByHandle.size());
    msgs.push_back(begin);

    for (const auto &[handle, rec] : m_devicesByHandle)
    {
        msgs.push_back(makeDeviceAddedMsg(rec));
    }

    for (const auto &[handle, rec] : m_sessionsByHandle)
    {
        msgs.push_back(makeSessionAddedMsg(rec));
    }

    vso_message_t end{};
    end.header.msg_type             = VSO_MSG_SNAPSHOT_END;
    end.body.snapshot_end.snapshot_id = snapshotId;
    msgs.push_back(end);

    return msgs;
}

std::vector<vso_message_t>
VmxBridge::drainPeakBatches()
{
    std::map<std::pair<uint8_t, uint16_t>, vso_uq1_15_t> pending;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_dirtyPeaks.empty())
        {
            return {};
        }
        pending.swap(m_dirtyPeaks);
    }

    std::vector<vso_message_t> batches;
    vso_message_t current{};
    current.header.msg_type = VSO_MSG_PEAK_BATCH;

    for (const auto &[key, peak] : pending)
    {
        if (current.body.peak_batch.count == VSO_MAX_PEAK_BATCH_ENTRIES)
        {
            batches.push_back(current);
            current                 = {};
            current.header.msg_type = VSO_MSG_PEAK_BATCH;
        }

        const uint8_t idx = current.body.peak_batch.count++;
        current.body.peak_batch.entries[idx].kind   = key.first;
        current.body.peak_batch.entries[idx].handle = key.second;
        current.body.peak_batch.entries[idx].peak   = peak;
    }

    if (current.body.peak_batch.count > 0u)
    {
        batches.push_back(current);
    }

    return batches;
}

/* ==== Command Execution ================================================== */

vso_status_t
VmxBridge::executeCommand(const vso_message_t &cmd)
{
    switch ((vso_msg_type_t)cmd.header.msg_type)
    {
    case VSO_MSG_SET_DEVICE_VOLUME:
    {
        std::shared_ptr<vmx::AudioDevice> dev;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_devicesByHandle.find(cmd.body.set_volume.handle);
            if (it != m_devicesByHandle.end())
            {
                dev = it->second.weakDevice.lock();
            }
        }
        if (!dev)
        {
            return VSO_STATUS_ERR_NOT_FOUND;
        }
        return dev->changeVolume(vso_uq1_15_to_float(cmd.body.set_volume.volume))
                   ? VSO_STATUS_OK
                   : VSO_STATUS_ERR_BACKEND_FAILED;
    }

    case VSO_MSG_SET_DEVICE_MUTE:
    {
        std::shared_ptr<vmx::AudioDevice> dev;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_devicesByHandle.find(cmd.body.set_mute.handle);
            if (it != m_devicesByHandle.end())
            {
                dev = it->second.weakDevice.lock();
            }
        }
        if (!dev)
        {
            return VSO_STATUS_ERR_NOT_FOUND;
        }
        return dev->changeMute(cmd.body.set_mute.is_muted != 0u)
                   ? VSO_STATUS_OK
                   : VSO_STATUS_ERR_BACKEND_FAILED;
    }

    case VSO_MSG_SET_SESSION_VOLUME:
    {
        std::shared_ptr<vmx::AudioSession> sess;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_sessionsByHandle.find(cmd.body.set_volume.handle);
            if (it != m_sessionsByHandle.end())
            {
                sess = it->second.weakSession.lock();
            }
        }
        if (!sess)
        {
            return VSO_STATUS_ERR_NOT_FOUND;
        }
        if (!sess->canControlVolume())
        {
            return VSO_STATUS_ERR_UNSUPPORTED;
        }
        return sess->changeVolume(vso_uq1_15_to_float(cmd.body.set_volume.volume))
                   ? VSO_STATUS_OK
                   : VSO_STATUS_ERR_BACKEND_FAILED;
    }

    case VSO_MSG_SET_SESSION_MUTE:
    {
        std::shared_ptr<vmx::AudioSession> sess;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_sessionsByHandle.find(cmd.body.set_mute.handle);
            if (it != m_sessionsByHandle.end())
            {
                sess = it->second.weakSession.lock();
            }
        }
        if (!sess)
        {
            return VSO_STATUS_ERR_NOT_FOUND;
        }
        if (!sess->canControlVolume())
        {
            return VSO_STATUS_ERR_UNSUPPORTED;
        }
        return sess->changeMute(cmd.body.set_mute.is_muted != 0u)
                   ? VSO_STATUS_OK
                   : VSO_STATUS_ERR_BACKEND_FAILED;
    }

    case VSO_MSG_SET_PEAK_PERIOD:
    {
        if (!m_mixer)
        {
            return VSO_STATUS_ERR_BACKEND_FAILED;
        }
        m_mixer->setPeakSamplingPeriod(std::chrono::milliseconds(cmd.body.set_peak_period.period_ms));
        return VSO_STATUS_OK;
    }

    default:
        return VSO_STATUS_ERR_UNKNOWN_MSG;
    }
}

/* ==== Internal Helpers =================================================== */

uint16_t
VmxBridge::allocateHandleLocked()
{
    for (uint32_t attempts = 0u; attempts < 65535u; ++attempts)
    {
        uint16_t candidate = m_nextHandle++;
        if (m_nextHandle == VSO_INVALID_HANDLE)
        {
            m_nextHandle = 1u;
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

void
VmxBridge::emitEvent(const vso_message_t &msg)
{
    EventCallback cb;
    {
        std::lock_guard<std::mutex> lock(m_cbMutex);
        cb = m_eventCallback;
    }
    if (cb)
    {
        cb(msg);
    }
}

void
VmxBridge::onDeviceAdded(
    const std::string              &deviceId,
    std::weak_ptr<vmx::AudioDevice> weakDevice)
{
    auto dev = weakDevice.lock();
    if (!dev)
    {
        return;
    }

    // Read initial properties outside m_mutex to preserve lock ordering.
    const std::string  name      = dev->getName();
    const uint8_t      state     = toWireDeviceState(dev->getState());
    const uint8_t      isDefault = dev->isDefault() ? 1u : 0u;
    const vso_uq1_15_t volume    = vso_uq1_15_from_float(dev->getVolume());
    const uint8_t      isMuted   = dev->isMuted() ? 1u : 0u;

    uint16_t                        deviceHandle = VSO_INVALID_HANDLE;
    std::shared_ptr<DeviceObserver> devObs;
    vso_message_t                   addedMsg{};

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_started || m_deviceIdToHandle.contains(deviceId))
        {
            return;
        }

        deviceHandle = allocateHandleLocked();
        if (deviceHandle == VSO_INVALID_HANDLE)
        {
            return;
        }

        devObs = std::make_shared<DeviceObserver>(this, deviceHandle, deviceId);

        DeviceRecord rec;
        rec.handle     = deviceHandle;
        rec.id         = deviceId;
        rec.weakDevice = weakDevice;
        rec.observer   = devObs;
        rec.name       = name;
        rec.state      = state;
        rec.isDefault  = isDefault;
        rec.volume     = volume;
        rec.isMuted    = isMuted;

        addedMsg = makeDeviceAddedMsg(rec);
        m_devicesByHandle.emplace(deviceHandle, std::move(rec));
        m_deviceIdToHandle.emplace(deviceId, deviceHandle);
    }

    emitEvent(addedMsg);

    dev->addObserver(devObs, false);

    const auto sessions = dev->getSessions();
    for (const auto &[sessionId, weakSession] : sessions)
    {
        onSessionAdded(deviceHandle, deviceId, sessionId, weakSession);
    }
}

void
VmxBridge::onDeviceRemoved(const std::string &deviceId)
{
    uint16_t                                                                                   deviceHandle = VSO_INVALID_HANDLE;
    std::weak_ptr<vmx::AudioDevice>                                                            weakDev;
    std::shared_ptr<DeviceObserver>                                                            devObs;
    std::vector<uint16_t>                                                                      removedSessionHandles;
    std::vector<std::pair<std::weak_ptr<vmx::AudioSession>, std::shared_ptr<SessionObserver>>> sessObservers;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto idIt = m_deviceIdToHandle.find(deviceId);
        if (idIt == m_deviceIdToHandle.end())
        {
            return;
        }

        deviceHandle = idIt->second;
        m_deviceIdToHandle.erase(idIt);

        auto devIt = m_devicesByHandle.find(deviceHandle);
        if (devIt != m_devicesByHandle.end())
        {
            weakDev = devIt->second.weakDevice;
            devObs  = std::move(devIt->second.observer);
            m_devicesByHandle.erase(devIt);
        }

        m_dirtyPeaks.erase({static_cast<uint8_t>(VSO_PEAK_TARGET_DEVICE), deviceHandle});

        // Cascade removal of all child sessions belonging to this device.
        for (auto it = m_sessionsByHandle.begin(); it != m_sessionsByHandle.end();)
        {
            if (it->second.deviceHandle == deviceHandle)
            {
                const uint16_t sessHandle = it->first;
                removedSessionHandles.push_back(sessHandle);
                m_sessionKeyToHandle.erase({deviceHandle, it->second.sessionId});
                m_dirtyPeaks.erase({static_cast<uint8_t>(VSO_PEAK_TARGET_SESSION), sessHandle});
                sessObservers.emplace_back(it->second.weakSession, std::move(it->second.observer));
                it = m_sessionsByHandle.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    if (auto dev = weakDev.lock(); dev && devObs)
    {
        dev->removeObserver(devObs);
    }
    for (auto &[weakSess, obs] : sessObservers)
    {
        if (auto sess = weakSess.lock(); sess && obs)
        {
            sess->removeObserver(obs);
        }
    }

    for (uint16_t sessHandle : removedSessionHandles)
    {
        vso_message_t msg{};
        msg.header.msg_type                   = VSO_MSG_SESSION_REMOVED;
        msg.body.session_removed.session_handle = sessHandle;
        emitEvent(msg);
    }

    vso_message_t devMsg{};
    devMsg.header.msg_type                 = VSO_MSG_DEVICE_REMOVED;
    devMsg.body.device_removed.device_handle = deviceHandle;
    emitEvent(devMsg);
}

void
VmxBridge::onDeviceNameChanged(uint16_t deviceHandle, const std::string &name)
{
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.name == name))
        {
            return;
        }
        it->second.name = name;
        msg.header.msg_type                 = VSO_MSG_DEVICE_UPDATED;
        msg.body.device_updated.device_handle = deviceHandle;
        msg.body.device_updated.field_mask    = VSO_DEV_FIELD_NAME;
        vso_copy_name(msg.body.device_updated.name, &msg.body.device_updated.name_len, name.data(), name.size());
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onDeviceStateChanged(uint16_t deviceHandle, vmx::AudioDevice::State state)
{
    const uint8_t wireState = toWireDeviceState(state);
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.state == wireState))
        {
            return;
        }
        it->second.state = wireState;
        msg.header.msg_type                 = VSO_MSG_DEVICE_UPDATED;
        msg.body.device_updated.device_handle = deviceHandle;
        msg.body.device_updated.field_mask    = VSO_DEV_FIELD_STATE;
        msg.body.device_updated.state         = wireState;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onDeviceDefaultChanged(uint16_t deviceHandle, bool isDefault)
{
    const uint8_t wireDefault = isDefault ? 1u : 0u;
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.isDefault == wireDefault))
        {
            return;
        }
        it->second.isDefault = wireDefault;
        msg.header.msg_type                 = VSO_MSG_DEVICE_UPDATED;
        msg.body.device_updated.device_handle = deviceHandle;
        msg.body.device_updated.field_mask    = VSO_DEV_FIELD_DEFAULT;
        msg.body.device_updated.is_default    = wireDefault;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onDeviceVolumeChanged(uint16_t deviceHandle, float volume)
{
    const vso_uq1_15_t wireVol = vso_uq1_15_from_float(volume);
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.volume == wireVol))
        {
            return;
        }
        it->second.volume = wireVol;
        msg.header.msg_type                 = VSO_MSG_DEVICE_UPDATED;
        msg.body.device_updated.device_handle = deviceHandle;
        msg.body.device_updated.field_mask    = VSO_DEV_FIELD_VOLUME;
        msg.body.device_updated.volume        = wireVol;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onDeviceMuteChanged(uint16_t deviceHandle, bool isMuted)
{
    const uint8_t wireMuted = isMuted ? 1u : 0u;
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_devicesByHandle.find(deviceHandle);
        if ((it == m_devicesByHandle.end()) || (it->second.isMuted == wireMuted))
        {
            return;
        }
        it->second.isMuted = wireMuted;
        msg.header.msg_type                 = VSO_MSG_DEVICE_UPDATED;
        msg.body.device_updated.device_handle = deviceHandle;
        msg.body.device_updated.field_mask    = VSO_DEV_FIELD_MUTE;
        msg.body.device_updated.is_muted      = wireMuted;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onDevicePeakSample(uint16_t deviceHandle, float peak)
{
    const vso_uq1_15_t wirePeak = vso_uq1_15_from_float(peak);
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_devicesByHandle.find(deviceHandle);
    if (it == m_devicesByHandle.end())
    {
        return;
    }
    if ((it->second.lastPeak != wirePeak) || (wirePeak > 0u))
    {
        it->second.lastPeak = wirePeak;
        m_dirtyPeaks[{static_cast<uint8_t>(VSO_PEAK_TARGET_DEVICE), deviceHandle}] = wirePeak;
    }
}

void
VmxBridge::onSessionAdded(
    uint16_t                         deviceHandle,
    const std::string               &deviceId,
    const std::string               &sessionId,
    std::weak_ptr<vmx::AudioSession> weakSession)
{
    auto sess = weakSession.lock();
    if (!sess)
    {
        return;
    }

    const uint32_t     pid            = sess->getProcessId();
    const std::string  name           = sess->getName();
    const uint8_t      state          = toWireSessionState(sess->getState());
    const uint8_t      capability     = toWireControlCapability(sess->getControlCapability());
    const uint8_t      isSystemSounds = sess->isSystemSounds() ? 1u : 0u;
    const vso_uq1_15_t volume         = vso_uq1_15_from_float(sess->getVolume());
    const uint8_t      isMuted        = sess->isMuted() ? 1u : 0u;

    uint16_t                         sessionHandle = VSO_INVALID_HANDLE;
    std::shared_ptr<SessionObserver> sessObs;
    vso_message_t                    addedMsg{};

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto key = std::make_pair(deviceHandle, sessionId);
        if (!m_started ||
            !m_devicesByHandle.contains(deviceHandle) ||
            m_sessionKeyToHandle.contains(key))
        {
            return;
        }

        sessionHandle = allocateHandleLocked();
        if (sessionHandle == VSO_INVALID_HANDLE)
        {
            return;
        }

        sessObs = std::make_shared<SessionObserver>(this, sessionHandle);

        SessionRecord rec;
        rec.handle            = sessionHandle;
        rec.deviceHandle      = deviceHandle;
        rec.deviceId          = deviceId;
        rec.sessionId         = sessionId;
        rec.weakSession       = weakSession;
        rec.observer          = sessObs;
        rec.processId         = pid;
        rec.name              = name;
        rec.state             = state;
        rec.controlCapability = capability;
        rec.isSystemSounds    = isSystemSounds;
        rec.volume            = volume;
        rec.isMuted           = isMuted;

        addedMsg = makeSessionAddedMsg(rec);
        m_sessionsByHandle.emplace(sessionHandle, std::move(rec));
        m_sessionKeyToHandle.emplace(key, sessionHandle);
    }

    emitEvent(addedMsg);
    sess->addObserver(sessObs, false);
}

void
VmxBridge::onSessionRemoved(uint16_t deviceHandle, const std::string &sessionId)
{
    uint16_t                         sessionHandle = VSO_INVALID_HANDLE;
    std::weak_ptr<vmx::AudioSession> weakSess;
    std::shared_ptr<SessionObserver> sessObs;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto keyIt = m_sessionKeyToHandle.find({deviceHandle, sessionId});
        if (keyIt == m_sessionKeyToHandle.end())
        {
            return;
        }

        sessionHandle = keyIt->second;
        m_sessionKeyToHandle.erase(keyIt);

        auto sessIt = m_sessionsByHandle.find(sessionHandle);
        if (sessIt != m_sessionsByHandle.end())
        {
            weakSess = sessIt->second.weakSession;
            sessObs  = std::move(sessIt->second.observer);
            m_sessionsByHandle.erase(sessIt);
        }

        m_dirtyPeaks.erase({static_cast<uint8_t>(VSO_PEAK_TARGET_SESSION), sessionHandle});
    }

    if (auto sess = weakSess.lock(); sess && sessObs)
    {
        sess->removeObserver(sessObs);
    }

    vso_message_t msg{};
    msg.header.msg_type                   = VSO_MSG_SESSION_REMOVED;
    msg.body.session_removed.session_handle = sessionHandle;
    emitEvent(msg);
}

void
VmxBridge::onSessionNameChanged(uint16_t sessionHandle, const std::string &name)
{
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.name == name))
        {
            return;
        }
        it->second.name = name;
        msg.header.msg_type                   = VSO_MSG_SESSION_UPDATED;
        msg.body.session_updated.session_handle = sessionHandle;
        msg.body.session_updated.field_mask     = VSO_SESS_FIELD_NAME;
        vso_copy_name(msg.body.session_updated.name, &msg.body.session_updated.name_len, name.data(), name.size());
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onSessionStateChanged(uint16_t sessionHandle, vmx::AudioSession::State state)
{
    const uint8_t wireState = toWireSessionState(state);
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.state == wireState))
        {
            return;
        }
        it->second.state = wireState;
        msg.header.msg_type                   = VSO_MSG_SESSION_UPDATED;
        msg.body.session_updated.session_handle = sessionHandle;
        msg.body.session_updated.field_mask     = VSO_SESS_FIELD_STATE;
        msg.body.session_updated.state          = wireState;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onSessionControlCapabilityChanged(
    uint16_t                             sessionHandle,
    vmx::AudioSession::ControlCapability capability)
{
    const uint8_t wireCap = toWireControlCapability(capability);
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.controlCapability == wireCap))
        {
            return;
        }
        it->second.controlCapability = wireCap;
        msg.header.msg_type                       = VSO_MSG_SESSION_UPDATED;
        msg.body.session_updated.session_handle     = sessionHandle;
        msg.body.session_updated.field_mask         = VSO_SESS_FIELD_CONTROL_CAPABILITY;
        msg.body.session_updated.control_capability = wireCap;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onSessionVolumeChanged(uint16_t sessionHandle, float volume)
{
    const vso_uq1_15_t wireVol = vso_uq1_15_from_float(volume);
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.volume == wireVol))
        {
            return;
        }
        it->second.volume = wireVol;
        msg.header.msg_type                   = VSO_MSG_SESSION_UPDATED;
        msg.body.session_updated.session_handle = sessionHandle;
        msg.body.session_updated.field_mask     = VSO_SESS_FIELD_VOLUME;
        msg.body.session_updated.volume         = wireVol;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onSessionMuteChanged(uint16_t sessionHandle, bool isMuted)
{
    const uint8_t wireMuted = isMuted ? 1u : 0u;
    vso_message_t msg{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_sessionsByHandle.find(sessionHandle);
        if ((it == m_sessionsByHandle.end()) || (it->second.isMuted == wireMuted))
        {
            return;
        }
        it->second.isMuted = wireMuted;
        msg.header.msg_type                   = VSO_MSG_SESSION_UPDATED;
        msg.body.session_updated.session_handle = sessionHandle;
        msg.body.session_updated.field_mask     = VSO_SESS_FIELD_MUTE;
        msg.body.session_updated.is_muted       = wireMuted;
        changed = true;
    }
    if (changed)
    {
        emitEvent(msg);
    }
}

void
VmxBridge::onSessionPeakSample(uint16_t sessionHandle, float peak)
{
    const vso_uq1_15_t wirePeak = vso_uq1_15_from_float(peak);
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_sessionsByHandle.find(sessionHandle);
    if (it == m_sessionsByHandle.end())
    {
        return;
    }
    if ((it->second.lastPeak != wirePeak) || (wirePeak > 0u))
    {
        it->second.lastPeak = wirePeak;
        m_dirtyPeaks[{static_cast<uint8_t>(VSO_PEAK_TARGET_SESSION), sessionHandle}] = wirePeak;
    }
}

uint8_t
VmxBridge::toWireDeviceState(vmx::AudioDevice::State state)
{
    switch (state)
    {
    case vmx::AudioDevice::State::Active:     return static_cast<uint8_t>(VSO_DEVICE_STATE_ACTIVE);
    case vmx::AudioDevice::State::Disabled:   return static_cast<uint8_t>(VSO_DEVICE_STATE_DISABLED);
    case vmx::AudioDevice::State::NotPresent: return static_cast<uint8_t>(VSO_DEVICE_STATE_NOT_PRESENT);
    case vmx::AudioDevice::State::Unplugged:  return static_cast<uint8_t>(VSO_DEVICE_STATE_UNPLUGGED);
    case vmx::AudioDevice::State::Unknown:
    default:                                  return static_cast<uint8_t>(VSO_DEVICE_STATE_UNKNOWN);
    }
}

uint8_t
VmxBridge::toWireSessionState(vmx::AudioSession::State state)
{
    switch (state)
    {
    case vmx::AudioSession::State::Active:   return static_cast<uint8_t>(VSO_SESSION_STATE_ACTIVE);
    case vmx::AudioSession::State::Inactive: return static_cast<uint8_t>(VSO_SESSION_STATE_INACTIVE);
    case vmx::AudioSession::State::Expired:  return static_cast<uint8_t>(VSO_SESSION_STATE_EXPIRED);
    case vmx::AudioSession::State::Unknown:
    default:                                 return static_cast<uint8_t>(VSO_SESSION_STATE_UNKNOWN);
    }
}

uint8_t
VmxBridge::toWireControlCapability(vmx::AudioSession::ControlCapability capability)
{
    switch (capability)
    {
    case vmx::AudioSession::ControlCapability::Full:                 return static_cast<uint8_t>(VSO_CONTROL_FULL);
    case vmx::AudioSession::ControlCapability::PendingAuthorization: return static_cast<uint8_t>(VSO_CONTROL_PENDING_AUTH);
    case vmx::AudioSession::ControlCapability::Unsupported:
    default:                                                         return static_cast<uint8_t>(VSO_CONTROL_UNSUPPORTED);
    }
}

vso_message_t
VmxBridge::makeDeviceAddedMsg(const DeviceRecord &rec)
{
    vso_message_t msg{};
    msg.header.msg_type               = VSO_MSG_DEVICE_ADDED;
    msg.body.device_added.device_handle = rec.handle;
    msg.body.device_added.state         = rec.state;
    msg.body.device_added.is_default    = rec.isDefault;
    msg.body.device_added.volume        = rec.volume;
    msg.body.device_added.is_muted      = rec.isMuted;
    vso_copy_name(msg.body.device_added.name, &msg.body.device_added.name_len, rec.name.data(), rec.name.size());
    return msg;
}

vso_message_t
VmxBridge::makeSessionAddedMsg(const SessionRecord &rec)
{
    vso_message_t msg{};
    msg.header.msg_type                     = VSO_MSG_SESSION_ADDED;
    msg.body.session_added.session_handle     = rec.handle;
    msg.body.session_added.device_handle      = rec.deviceHandle;
    msg.body.session_added.process_id         = rec.processId;
    msg.body.session_added.state              = rec.state;
    msg.body.session_added.control_capability = rec.controlCapability;
    msg.body.session_added.is_system_sounds   = rec.isSystemSounds;
    msg.body.session_added.volume             = rec.volume;
    msg.body.session_added.is_muted           = rec.isMuted;
    vso_copy_name(msg.body.session_added.name, &msg.body.session_added.name_len, rec.name.data(), rec.name.size());
    return msg;
}

} // namespace vso::server
