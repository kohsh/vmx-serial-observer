/**
 * @file LocalMixerObserver.cpp
 * @ingroup vmxdeck_local_mixer
 * @brief The native app UI's observer of the shared mixer.
 */

/* ==== Application Includes ================================================ */
#include "LocalMixerState.h"
#include <vmxdeck/local_mixer/LocalMixerObserver.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace vmxdeck::local_mixer
{

/* ==== Forward Declarations ================================================ */

namespace
{
bool clampVolume(float &volume);
} // namespace

/* ==== Public Function Implementations ===================================== */

LocalMixerObserver::LocalMixerObserver
(
    std::shared_ptr<vmxdeck::mixer_host::MixerHost> pHost
)
: m_pHost(std::move(pHost))
{
    if (!m_pHost)
    {
        throw std::invalid_argument("LocalMixerObserver needs a mixer host");
    }
    m_pState =
        std::make_shared<LocalMixerState>(m_pHost->mixer(), kMaxQueuedEvents);
}

LocalMixerObserver::~LocalMixerObserver()
{
    try
    {
        setWakeCallback(nullptr);
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

void
LocalMixerObserver::start()
{
    {
        const std::scoped_lock lock(m_controlMutex);
        if (m_bRunning)
        {
            return;
        }
        m_bRunning    = true;
        m_peakRequest = m_pHost->requestPeakPeriod(m_peakPeriod);
    }
    m_pState->start();
}

void
LocalMixerObserver::stop()
{
    {
        const std::scoped_lock lock(m_controlMutex);
        if (!m_bRunning)
        {
            return;
        }
        m_bRunning = false;
        m_peakRequest.reset();
    }
    m_pState->stop();
}

bool
LocalMixerObserver::isRunning() const
{
    const std::scoped_lock lock(m_controlMutex);
    return m_bRunning;
}

void
LocalMixerObserver::setWakeCallback
(
    WakeCallback callback
)
{
    m_pState->setWakeCallback(std::move(callback));
}

LocalMixerSnapshot
LocalMixerObserver::snapshot() const
{
    return m_pState->snapshot();
}

std::vector<LocalMixerEvent>
LocalMixerObserver::takeEvents()
{
    return m_pState->takeEvents();
}

std::vector<LocalPeak>
LocalMixerObserver::takePeaks()
{
    return m_pState->takePeaks();
}

void
LocalMixerObserver::setPeakPeriod
(
    std::chrono::milliseconds period
)
{
    const std::scoped_lock lock(m_controlMutex);
    m_peakPeriod = std::max(period, std::chrono::milliseconds(0));
    m_peakRequest.update(m_peakPeriod); // no-op while stopped
}

LocalCommandStatus
LocalMixerObserver::setDeviceVolume
(
    const std::string &deviceId,
    float              volume
)
{
    if (!clampVolume(volume))
    {
        return LocalCommandStatus::InvalidValue;
    }
    const auto pDevice = m_pState->lockDevice(deviceId);
    if (!pDevice)
    {
        return LocalCommandStatus::UnknownTarget;
    }
    return pDevice->changeVolume(volume) ? LocalCommandStatus::Ok
                                         : LocalCommandStatus::BackendFailed;
}

LocalCommandStatus
LocalMixerObserver::setDeviceMute
(
    const std::string &deviceId,
    bool               bMuted
)
{
    const auto pDevice = m_pState->lockDevice(deviceId);
    if (!pDevice)
    {
        return LocalCommandStatus::UnknownTarget;
    }
    return pDevice->changeMute(bMuted) ? LocalCommandStatus::Ok
                                       : LocalCommandStatus::BackendFailed;
}

LocalCommandStatus
LocalMixerObserver::setSessionVolume
(
    const std::string &deviceId,
    const std::string &sessionId,
    float              volume
)
{
    if (!clampVolume(volume))
    {
        return LocalCommandStatus::InvalidValue;
    }
    const auto [pSession, capability] =
        m_pState->lockSession({deviceId, sessionId});
    if (!pSession)
    {
        return LocalCommandStatus::UnknownTarget;
    }
    if (capability != LocalControlCapability::Full)
    {
        return LocalCommandStatus::NotControllable;
    }
    return pSession->changeVolume(volume) ? LocalCommandStatus::Ok
                                          : LocalCommandStatus::BackendFailed;
}

LocalCommandStatus
LocalMixerObserver::setSessionMute
(
    const std::string &deviceId,
    const std::string &sessionId,
    bool               bMuted
)
{
    const auto [pSession, capability] =
        m_pState->lockSession({deviceId, sessionId});
    if (!pSession)
    {
        return LocalCommandStatus::UnknownTarget;
    }
    if (capability != LocalControlCapability::Full)
    {
        return LocalCommandStatus::NotControllable;
    }
    return pSession->changeMute(bMuted) ? LocalCommandStatus::Ok
                                        : LocalCommandStatus::BackendFailed;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

/** @brief Clamps to 0.0 to 1.0; false for NaN. */
bool
clampVolume
(
    float &volume
)
{
    if (std::isnan(volume))
    {
        return false;
    }
    volume = std::clamp(volume, 0.0F, 1.0F);
    return true;
}

} // namespace

} // namespace vmxdeck::local_mixer
