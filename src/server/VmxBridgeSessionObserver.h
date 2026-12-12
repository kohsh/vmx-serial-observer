/**
 * @file VmxBridgeSessionObserver.h
 * @ingroup vmxdeck_server
 * @brief `vmxdeck::server::VmxBridge::SessionObserver` (private to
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
 * @brief Forwards one `vmx::AudioSession`'s property and peak notifications to
 *        the owning `VmxBridge`, tagged with the session's wire handle.
 *
 * A nested class so it may call `VmxBridge`'s private event handlers.
 */
class VmxBridge::SessionObserver final : public vmx::AudioSession::Observer
{
  public:
    SessionObserver(std::shared_ptr<OwnerLink> pLink, uint16_t sessionHandle);
    void onNameChange(std::string name) override;
    void onIconPathChange(std::string iconPath) override;
    void onStateChange(vmx::AudioSession::State state) override;
    void onVolumeChange(float volume) override;
    void onMuteChange(bool bMuted) override;
    void onPeakSample(float peak) override;
    void onControlCapabilityChange(
        vmx::AudioSession::ControlCapability capability
    ) override;

  private:
    std::shared_ptr<OwnerLink> m_pLink; /**< The way back to the bridge. */
    uint16_t                   m_sessionHandle;
};

} // namespace vmxdeck::server
