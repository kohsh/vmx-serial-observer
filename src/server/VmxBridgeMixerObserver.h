/**
 * @file VmxBridgeMixerObserver.h
 * @ingroup vmxdeck_server
 * @brief `vmxdeck::server::VmxBridge::MixerObserver` (private to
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
 * @brief Forwards `vmx::VolumeMixer` device add/remove notifications to the
 *        owning `VmxBridge`.
 *
 * A nested class so it may call `VmxBridge`'s private event handlers.
 */
class VmxBridge::MixerObserver final : public vmx::VolumeMixer::Observer
{
  public:
    explicit MixerObserver(std::shared_ptr<OwnerLink> pLink);
    void onAudioDeviceAdded(
        const std::string              &audioDeviceId,
        std::weak_ptr<vmx::AudioDevice> pAudioDevice
    ) override;
    void onAudioDeviceRemoved(const std::string &audioDeviceId) override;

  private:
    std::shared_ptr<OwnerLink> m_pLink; /**< The way back to the bridge. */
};

} // namespace vmxdeck::server
