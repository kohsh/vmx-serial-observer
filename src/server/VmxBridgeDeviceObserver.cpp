/**
 * @file VmxBridgeDeviceObserver.cpp
 * @brief `vso::server::VmxBridge::DeviceObserver` forwarding implementation.
 */

/* ==== Application Includes ================================================ */
#include "VmxBridgeDeviceObserver.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vso::server
{

/* ==== Public Function Implementations ===================================== */

VmxBridge::DeviceObserver::DeviceObserver
(
    VmxBridge  *pOwner,
    uint16_t    deviceHandle,
    std::string deviceId
)
: m_pOwner(pOwner), m_deviceHandle(deviceHandle),
  m_deviceId(std::move(deviceId))
{
}

void
VmxBridge::DeviceObserver::onNameChange
(
    std::string name
)
{
    m_pOwner->onDeviceNameChanged(m_deviceHandle, name);
}

void
VmxBridge::DeviceObserver::onIconPathChange
(
    std::string /*iconPath*/
)
{
}

void
VmxBridge::DeviceObserver::onStateChange
(
    vmx::AudioDevice::State state
)
{
    m_pOwner->onDeviceStateChanged(m_deviceHandle, state);
}

void
VmxBridge::DeviceObserver::onDefaultChange
(
    bool bIsDefaultDevice
)
{
    m_pOwner->onDeviceDefaultChanged(m_deviceHandle, bIsDefaultDevice);
}

void
VmxBridge::DeviceObserver::onVolumeChange
(
    float volume
)
{
    m_pOwner->onDeviceVolumeChanged(m_deviceHandle, volume);
}

void
VmxBridge::DeviceObserver::onMuteChange
(
    bool bMuted
)
{
    m_pOwner->onDeviceMuteChanged(m_deviceHandle, bMuted);
}

void
VmxBridge::DeviceObserver::onPeakSample
(
    float peak
)
{
    m_pOwner->onDevicePeakSample(m_deviceHandle, peak);
}

void
VmxBridge::DeviceObserver::onAudioSessionAdded
(
    const std::string               &audioSessionId,
    std::weak_ptr<vmx::AudioSession> pAudioSession
)
{
    m_pOwner->onSessionAdded(
        m_deviceHandle, m_deviceId, audioSessionId, std::move(pAudioSession)
    );
}

void
VmxBridge::DeviceObserver::onAudioSessionRemoved
(
    const std::string &audioSessionId
)
{
    m_pOwner->onSessionRemoved(m_deviceHandle, audioSessionId);
}

} // namespace vso::server
