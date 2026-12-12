/**
 * @file VmxBridgeDeviceObserver.cpp
 * @brief `vmxdeck::server::VmxBridge::DeviceObserver` forwarding implementation.
 */

/* ==== Application Includes ================================================ */
#include "VmxBridgeDeviceObserver.h"
#include "VmxBridgeOwnerLink.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::server
{

/* ==== Public Function Implementations ===================================== */

VmxBridge::DeviceObserver::DeviceObserver
(
    std::shared_ptr<OwnerLink> pLink,
    uint16_t                   deviceHandle,
    std::string                deviceId
)
: m_pLink(std::move(pLink)), m_deviceHandle(deviceHandle),
  m_deviceId(std::move(deviceId))
{
}

void
VmxBridge::DeviceObserver::onNameChange
(
    std::string name
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onDeviceNameChanged(m_deviceHandle, name); });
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
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onDeviceStateChanged(m_deviceHandle, state); });
}

void
VmxBridge::DeviceObserver::onDefaultChange
(
    bool bIsDefaultDevice
)
{
    m_pLink->call(
        [&](VmxBridge &owner)
        { owner.onDeviceDefaultChanged(m_deviceHandle, bIsDefaultDevice); }
    );
}

void
VmxBridge::DeviceObserver::onVolumeChange
(
    float volume
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onDeviceVolumeChanged(m_deviceHandle, volume); });
}

void
VmxBridge::DeviceObserver::onMuteChange
(
    bool bMuted
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onDeviceMuteChanged(m_deviceHandle, bMuted); });
}

void
VmxBridge::DeviceObserver::onPeakSample
(
    float peak
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onDevicePeakSample(m_deviceHandle, peak); });
}

void
VmxBridge::DeviceObserver::onAudioSessionAdded
(
    const std::string               &audioSessionId,
    std::weak_ptr<vmx::AudioSession> pAudioSession
)
{
    m_pLink->call(
        [&](VmxBridge &owner)
        {
            owner.onSessionAdded(
                m_deviceHandle, m_deviceId, audioSessionId,
                std::move(pAudioSession)
            );
        }
    );
}

void
VmxBridge::DeviceObserver::onAudioSessionRemoved
(
    const std::string &audioSessionId
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onSessionRemoved(m_deviceHandle, audioSessionId); });
}

} // namespace vmxdeck::server
