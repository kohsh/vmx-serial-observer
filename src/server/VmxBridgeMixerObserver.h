/**
 * @file VmxBridgeMixerObserver.h
 * @ingroup vso_server
 * @brief `vso::server::VmxBridge::MixerObserver` (private to
 *        `vso::server_core`).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vso/server/VmxBridge.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <memory>
#include <string>

namespace vso::server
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
    explicit MixerObserver(VmxBridge *pOwner);
    void onAudioDeviceAdded(
        const std::string              &audioDeviceId,
        std::weak_ptr<vmx::AudioDevice> pAudioDevice
    ) override;
    void onAudioDeviceRemoved(const std::string &audioDeviceId) override;

  private:
    VmxBridge *m_pOwner;
};

} // namespace vso::server
