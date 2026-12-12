/**
 * @file LocalMixerState.cpp
 * @ingroup vmxdeck_local_mixer
 * @brief Model, event queue and vmx bookkeeping behind
 *        `vmxdeck::local_mixer::LocalMixerObserver`.
 */

/* ==== Application Includes ================================================ */
#include "LocalMixerState.h"

#include "DeviceAdapter.h"
#include "LocalMixerConversions.h"
#include "MixerAdapter.h"
#include "SessionAdapter.h"

/* ==== Standard Library Includes =========================================== */
#include <iterator>
#include <utility>

namespace vmxdeck::local_mixer
{

/* ==== Internal Types ====================================================== */

namespace
{
/** @brief How many wake callbacks this thread is currently inside. */
thread_local size_t wakeDepthOnThread = 0U;
} // namespace

/* ==== Public Function Implementations ===================================== */

LocalMixerState::LocalMixerState
(
    std::shared_ptr<vmx::VolumeMixer> pMixer,
    size_t                            maxEvents
)
: m_pMixer(std::move(pMixer)), m_maxEvents(maxEvents)
{
}

void
LocalMixerState::start()
{
    std::shared_ptr<MixerAdapter> pAdapter;
    {
        const std::scoped_lock lock(m_mutex);
        if (m_bRunning)
        {
            return;
        }
        m_bRunning      = true;
        m_pMixerAdapter = std::make_shared<MixerAdapter>(weak_from_this());
        pAdapter        = m_pMixerAdapter;
    }
    // Attach first so no arrival is missed, then seed what is already there;
    // onDeviceAdded() ignores a device it already knows.
    m_pMixer->addObserver(pAdapter, false);
    for (const auto &[deviceId, pWeakDevice] : m_pMixer->getDevices())
    {
        onDeviceAdded(deviceId, pWeakDevice);
    }
}

void
LocalMixerState::stop()
{
    std::shared_ptr<MixerAdapter>      pMixerAdapter;
    std::map<std::string, DeviceEntry> devices;
    std::map<SessionKey, SessionEntry> sessions;
    {
        const std::scoped_lock lock(m_mutex);
        if (!m_bRunning)
        {
            return;
        }
        m_bRunning    = false;
        pMixerAdapter = std::move(m_pMixerAdapter);
        devices       = std::move(m_devices);
        sessions      = std::move(m_sessions);
        m_devices.clear();
        m_sessions.clear();
        m_events.clear();
        m_peaks.clear();
        m_bResyncPending = false;
        m_bWakeArmed     = true;
    }
    if (pMixerAdapter)
    {
        m_pMixer->removeObserver(pMixerAdapter);
    }
    for (auto &[deviceId, entry] : devices)
    {
        (void)deviceId;
        if (const auto pDevice = entry.pWeakDevice.lock())
        {
            pDevice->removeObserver(entry.pAdapter);
        }
    }
    for (auto &[key, entry] : sessions)
    {
        (void)key;
        if (const auto pSession = entry.pWeakSession.lock())
        {
            pSession->removeObserver(entry.pAdapter);
        }
    }
}

void
LocalMixerState::setWakeCallback
(
    std::function<void()> callback
)
{
    std::unique_lock<std::mutex> lock(m_wakeMutex);
    m_wakeCallback = std::move(callback);
    // Wait for calls running on other threads (not one this thread is in).
    const size_t ownInFlight = wakeDepthOnThread;
    m_wakeIdleCv.wait(
        lock, [this, ownInFlight] { return m_wakeInFlight <= ownInFlight; }
    );
}

LocalMixerSnapshot
LocalMixerState::snapshot() const
{
    LocalMixerSnapshot     snap;
    const std::scoped_lock lock(m_mutex);
    for (const auto &[deviceId, entry] : m_devices)
    {
        (void)deviceId;
        if (entry.bAnnounced)
        {
            snap.devices.push_back(entry.record);
        }
    }
    for (const auto &[key, entry] : m_sessions)
    {
        (void)key;
        if (entry.bAnnounced)
        {
            snap.sessions.push_back(entry.record);
        }
    }
    return snap;
}

std::vector<LocalMixerEvent>
LocalMixerState::takeEvents()
{
    const std::scoped_lock       lock(m_mutex);
    std::vector<LocalMixerEvent> out(
        std::make_move_iterator(m_events.begin()),
        std::make_move_iterator(m_events.end())
    );
    m_events.clear();
    m_bResyncPending = false;
    m_bWakeArmed     = true;
    return out;
}

std::vector<LocalPeak>
LocalMixerState::takePeaks()
{
    const std::scoped_lock lock(m_mutex);
    std::vector<LocalPeak> out;
    out.reserve(m_peaks.size());
    for (auto &[key, peak] : m_peaks)
    {
        (void)key;
        out.push_back(std::move(peak));
    }
    m_peaks.clear();
    m_bWakeArmed = true;
    return out;
}

std::shared_ptr<vmx::AudioDevice>
LocalMixerState::lockDevice
(
    const std::string &deviceId
) const
{
    std::weak_ptr<vmx::AudioDevice> pWeak;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devices.find(deviceId);
        if ((it == m_devices.end()) || !it->second.bAnnounced)
        {
            return nullptr;
        }
        pWeak = it->second.pWeakDevice;
    }
    return pWeak.lock();
}

std::pair<std::shared_ptr<vmx::AudioSession>, LocalControlCapability>
LocalMixerState::lockSession
(
    const SessionKey &key
) const
{
    std::weak_ptr<vmx::AudioSession> pWeak;
    LocalControlCapability capability = LocalControlCapability::Unsupported;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessions.find(key);
        if ((it == m_sessions.end()) || !it->second.bAnnounced)
        {
            return {nullptr, capability};
        }
        pWeak      = it->second.pWeakSession;
        capability = it->second.record.controlCapability;
    }
    return {pWeak.lock(), capability};
}

/* ---- Devices ------------------------------------------------------------- */

void
LocalMixerState::onDeviceAdded
(
    const std::string                     &deviceId,
    const std::weak_ptr<vmx::AudioDevice> &pWeakDevice
)
{
    const auto pDevice = pWeakDevice.lock();
    if (!pDevice)
    {
        return;
    }
    std::shared_ptr<DeviceAdapter> pAdapter;
    {
        const std::scoped_lock lock(m_mutex);
        if (!m_bRunning || m_devices.contains(deviceId))
        {
            return;
        }
        pAdapter = std::make_shared<DeviceAdapter>(weak_from_this(), deviceId);
        DeviceEntry entry;
        entry.pWeakDevice = pWeakDevice;
        entry.pAdapter    = pAdapter;
        m_devices.emplace(deviceId, std::move(entry));
    }

    // Attach before reading, so a change made meanwhile is either read here or
    // delivered afterwards.
    pDevice->addObserver(pAdapter, false);
    LocalDevice record;
    record.id         = deviceId;
    record.name       = pDevice->getName();
    record.iconPath   = pDevice->getIconPath();
    record.state      = toLocalDeviceState(pDevice->getState());
    record.bIsDefault = pDevice->isDefault();
    record.volume     = pDevice->getVolume();
    record.bIsMuted   = pDevice->isMuted();

    bool bWake    = false;
    bool bRemoved = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devices.find(deviceId);
        if ((it == m_devices.end()) || (it->second.pAdapter != pAdapter))
        {
            bRemoved = true; // removed (or stopped) meanwhile
        }
        else
        {
            it->second.record     = record;
            it->second.bAnnounced = true;
            bWake                 = pushEventLocked(
                {
                    .kind    = LocalMixerEventKind::DeviceAdded,
                    .device  = record,
                    .session = {},
                }
            );
        }
    }
    if (bRemoved)
    {
        pDevice->removeObserver(pAdapter);
        return;
    }
    if (bWake)
    {
        wake();
    }
    for (const auto &[sessionId, pWeakSession] : pDevice->getSessions())
    {
        onSessionAdded({deviceId, sessionId}, pWeakSession);
    }
}

void
LocalMixerState::onDeviceRemoved
(
    const std::string &deviceId
)
{
    std::vector<SessionEntry> removedSessions;
    DeviceEntry               removedDevice;
    bool                      bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devices.find(deviceId);
        if (it == m_devices.end())
        {
            return;
        }
        for (auto sit = m_sessions.begin(); sit != m_sessions.end();)
        {
            if (sit->first.first != deviceId)
            {
                ++sit;
                continue;
            }
            if (sit->second.bAnnounced)
            {
                LocalMixerEvent event{
                    .kind    = LocalMixerEventKind::SessionRemoved,
                    .device  = {},
                    .session = {},
                };
                event.session.deviceId  = deviceId;
                event.session.id        = sit->first.second;
                bWake                  |= pushEventLocked(std::move(event));
            }
            m_peaks.erase(sit->first);
            removedSessions.push_back(std::move(sit->second));
            sit = m_sessions.erase(sit);
        }
        if (it->second.bAnnounced)
        {
            LocalMixerEvent event{
                .kind    = LocalMixerEventKind::DeviceRemoved,
                .device  = {},
                .session = {},
            };
            event.device.id  = deviceId;
            bWake           |= pushEventLocked(std::move(event));
        }
        m_peaks.erase({deviceId, std::string()});
        removedDevice = std::move(it->second);
        m_devices.erase(it);
    }
    for (const auto &entry : removedSessions)
    {
        if (const auto pSession = entry.pWeakSession.lock())
        {
            pSession->removeObserver(entry.pAdapter);
        }
    }
    if (const auto pDevice = removedDevice.pWeakDevice.lock())
    {
        pDevice->removeObserver(removedDevice.pAdapter);
    }
    if (bWake)
    {
        wake();
    }
}

void
LocalMixerState::updateDevice
(
    const std::string                        &deviceId,
    const std::function<void(LocalDevice &)> &apply
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_devices.find(deviceId);
        if (it == m_devices.end())
        {
            return;
        }
        apply(it->second.record);
        if (it->second.bAnnounced)
        {
            bWake = pushEventLocked(
                {
                    .kind    = LocalMixerEventKind::DeviceUpdated,
                    .device  = it->second.record,
                    .session = {},
                }
            );
        }
    }
    if (bWake)
    {
        wake();
    }
}

void
LocalMixerState::onDevicePeak
(
    const std::string &deviceId,
    float              peak
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        if (!m_devices.contains(deviceId))
        {
            return;
        }
        m_peaks[{deviceId, std::string()}] = LocalPeak{
            .target    = LocalPeakTarget::Device,
            .deviceId  = deviceId,
            .sessionId = {},
            .level     = peak,
        };
        bWake = armWakeLocked();
    }
    if (bWake)
    {
        wake();
    }
}

/* ---- Sessions ------------------------------------------------------------ */

void
LocalMixerState::onSessionAdded
(
    const SessionKey                       &key,
    const std::weak_ptr<vmx::AudioSession> &pWeakSession
)
{
    const auto pSession = pWeakSession.lock();
    if (!pSession)
    {
        return;
    }
    std::shared_ptr<SessionAdapter> pAdapter;
    {
        const std::scoped_lock lock(m_mutex);
        if (!m_bRunning || !m_devices.contains(key.first) ||
            m_sessions.contains(key))
        {
            return;
        }
        pAdapter = std::make_shared<SessionAdapter>(weak_from_this(), key);
        SessionEntry entry;
        entry.pWeakSession = pWeakSession;
        entry.pAdapter     = pAdapter;
        m_sessions.emplace(key, std::move(entry));
    }

    pSession->addObserver(pAdapter, false);
    LocalSession record;
    record.deviceId  = key.first;
    record.id        = key.second;
    record.processId = pSession->getProcessId();
    record.name      = pSession->getName();
    record.iconPath  = pSession->getIconPath();
    record.state     = toLocalSessionState(pSession->getState());
    record.controlCapability =
        toLocalControlCapability(pSession->getControlCapability());
    record.bIsSystemSounds = pSession->isSystemSounds();
    record.volume          = pSession->getVolume();
    record.bIsMuted        = pSession->isMuted();

    bool bWake    = false;
    bool bRemoved = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessions.find(key);
        if ((it == m_sessions.end()) || (it->second.pAdapter != pAdapter))
        {
            bRemoved = true;
        }
        else
        {
            it->second.record     = record;
            it->second.bAnnounced = true;
            bWake                 = pushEventLocked(
                {
                    .kind    = LocalMixerEventKind::SessionAdded,
                    .device  = {},
                    .session = record,
                }
            );
        }
    }
    if (bRemoved)
    {
        pSession->removeObserver(pAdapter);
        return;
    }
    if (bWake)
    {
        wake();
    }
}

void
LocalMixerState::onSessionRemoved
(
    const SessionKey &key
)
{
    SessionEntry removed;
    bool         bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessions.find(key);
        if (it == m_sessions.end())
        {
            return;
        }
        if (it->second.bAnnounced)
        {
            LocalMixerEvent event{
                .kind    = LocalMixerEventKind::SessionRemoved,
                .device  = {},
                .session = {},
            };
            event.session.deviceId = key.first;
            event.session.id       = key.second;
            bWake                  = pushEventLocked(std::move(event));
        }
        m_peaks.erase(key);
        removed = std::move(it->second);
        m_sessions.erase(it);
    }
    if (const auto pSession = removed.pWeakSession.lock())
    {
        pSession->removeObserver(removed.pAdapter);
    }
    if (bWake)
    {
        wake();
    }
}

void
LocalMixerState::updateSession
(
    const SessionKey                          &key,
    const std::function<void(LocalSession &)> &apply
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto             it = m_sessions.find(key);
        if (it == m_sessions.end())
        {
            return;
        }
        apply(it->second.record);
        if (it->second.bAnnounced)
        {
            bWake = pushEventLocked(
                {
                    .kind    = LocalMixerEventKind::SessionUpdated,
                    .device  = {},
                    .session = it->second.record,
                }
            );
        }
    }
    if (bWake)
    {
        wake();
    }
}

void
LocalMixerState::onSessionPeak
(
    const SessionKey &key,
    float             peak
)
{
    bool bWake = false;
    {
        const std::scoped_lock lock(m_mutex);
        if (!m_sessions.contains(key))
        {
            return;
        }
        m_peaks[key] = LocalPeak{
            .target    = LocalPeakTarget::Session,
            .deviceId  = key.first,
            .sessionId = key.second,
            .level     = peak,
        };
        bWake = armWakeLocked();
    }
    if (bWake)
    {
        wake();
    }
}

/* ==== Private Function Implementations ==================================== */

bool
LocalMixerState::pushEventLocked
(
    LocalMixerEvent event
)
{
    if (m_bResyncPending)
    {
        return false; // the UI will rebuild from snapshot() anyway
    }
    if (m_events.size() >= m_maxEvents)
    {
        m_events.clear();
        m_events.push_back(
            {
                .kind    = LocalMixerEventKind::Resync,
                .device  = {},
                .session = {},
            }
        );
        m_bResyncPending = true;
        return armWakeLocked();
    }
    m_events.push_back(std::move(event));
    return armWakeLocked();
}

bool
LocalMixerState::armWakeLocked()
{
    if (!m_bWakeArmed)
    {
        return false;
    }
    m_bWakeArmed = false;
    return true;
}

void
LocalMixerState::wake()
{
    std::function<void()> callback;
    {
        const std::scoped_lock lock(m_wakeMutex);
        if (!m_wakeCallback)
        {
            return;
        }
        callback = m_wakeCallback;
        ++m_wakeInFlight;
    }
    ++wakeDepthOnThread;
    try
    {
        callback();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // A throwing UI callback must not take down vmx's dispatch thread.
    }
    --wakeDepthOnThread;
    {
        const std::scoped_lock lock(m_wakeMutex);
        --m_wakeInFlight;
    }
    m_wakeIdleCv.notify_all();
}

} // namespace vmxdeck::local_mixer
