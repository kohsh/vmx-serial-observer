/**
 * @file DeviceAdapter.cpp
 * @ingroup vmxdeck_local_mixer
 * @brief vmx device observer for `vmxdeck::local_mixer::LocalMixerState`.
 */

/* ==== Application Includes ================================================ */
#include "DeviceAdapter.h"

#include "LocalMixerConversions.h"
#include "LocalMixerState.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::local_mixer
{

/* ==== Public Function Implementations ===================================== */

DeviceAdapter::DeviceAdapter
(
    std::weak_ptr<LocalMixerState> pState,
    std::string                    deviceId
)
: m_pState(std::move(pState)), m_deviceId(std::move(deviceId))
{
}

void
DeviceAdapter::onNameChange
(
    std::string name
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateDevice(
            m_deviceId, [&name](LocalDevice &d) { d.name = std::move(name); }
        );
    }
}

void
DeviceAdapter::onIconPathChange
(
    std::string iconPath
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateDevice(
            m_deviceId,
            [&iconPath](LocalDevice &d) { d.iconPath = std::move(iconPath); }
        );
    }
}

void
DeviceAdapter::onStateChange
(
    vmx::AudioDevice::State state
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateDevice(
            m_deviceId,
            [state](LocalDevice &d) { d.state = toLocalDeviceState(state); }
        );
    }
}

void
DeviceAdapter::onDefaultChange
(
    bool bIsDefaultDevice
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateDevice(
            m_deviceId, [bIsDefaultDevice](LocalDevice &d)
            { d.bIsDefault = bIsDefaultDevice; }
        );
    }
}

void
DeviceAdapter::onVolumeChange
(
    float volume
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateDevice(
            m_deviceId, [volume](LocalDevice &d) { d.volume = volume; }
        );
    }
}

void
DeviceAdapter::onMuteChange
(
    bool bMuted
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateDevice(
            m_deviceId, [bMuted](LocalDevice &d) { d.bIsMuted = bMuted; }
        );
    }
}

void
DeviceAdapter::onPeakSample
(
    float peak
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->onDevicePeak(m_deviceId, peak);
    }
}

void
DeviceAdapter::onAudioSessionAdded
(
    const std::string               &audioSessionId,
    std::weak_ptr<vmx::AudioSession> pAudioSession
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->onSessionAdded({m_deviceId, audioSessionId}, pAudioSession);
    }
}

void
DeviceAdapter::onAudioSessionRemoved
(
    const std::string &audioSessionId
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->onSessionRemoved({m_deviceId, audioSessionId});
    }
}

} // namespace vmxdeck::local_mixer
