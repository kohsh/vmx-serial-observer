/**
 * @file VmxBridgeDeviceObserver.h
 * @ingroup vmxdeck_server
 * @brief `vmxdeck::server::VmxBridge::DeviceObserver` (private to
 *        `vmxdeck::server_core`).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server/VmxBridge.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <memory>
#include <string>

namespace vmxdeck::server
{

/**
 * @brief Forwards one `vmx::AudioDevice`'s property, peak and session
 *        add/remove notifications to the owning `VmxBridge`, tagged with the
 *        device's wire handle.
 *
 * A nested class so it may call `VmxBridge`'s private event handlers.
 */
class VmxBridge::DeviceObserver final : public vmx::AudioDevice::Observer
{
  public:
    DeviceObserver(
        std::shared_ptr<OwnerLink> pLink,
        uint16_t                   deviceHandle,
        std::string                deviceId
    );
    void onNameChange(std::string name) override;
    void onIconPathChange(std::string iconPath) override;
    void onStateChange(vmx::AudioDevice::State state) override;
    void onDefaultChange(bool bIsDefaultDevice) override;
    void onVolumeChange(float volume) override;
    void onMuteChange(bool bMuted) override;
    void onPeakSample(float peak) override;
    void onAudioSessionAdded(
        const std::string               &audioSessionId,
        std::weak_ptr<vmx::AudioSession> pAudioSession
    ) override;
    void onAudioSessionRemoved(const std::string &audioSessionId) override;

  private:
    std::shared_ptr<OwnerLink> m_pLink; /**< The way back to the bridge. */
    uint16_t                   m_deviceHandle;
    std::string                m_deviceId;
};

} // namespace vmxdeck::server
