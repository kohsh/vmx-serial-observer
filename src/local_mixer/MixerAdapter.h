/**
 * @file MixerAdapter.h
 * @ingroup vmxdeck_local_mixer
 * @brief Forwards `vmx::VolumeMixer` device arrivals and removals to
 *        `vmxdeck::local_mixer::LocalMixerState`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/VolumeMixer.h>

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <string>

namespace vmxdeck::local_mixer
{

class LocalMixerState;

/** @brief vmx mixer observer reporting into a weakly held state. */
class MixerAdapter final : public vmx::VolumeMixer::Observer
{
  public:
    explicit MixerAdapter(std::weak_ptr<LocalMixerState> pState);

    void onAudioDeviceAdded(
        const std::string              &audioDeviceId,
        std::weak_ptr<vmx::AudioDevice> pAudioDevice
    ) override;
    void onAudioDeviceRemoved(const std::string &audioDeviceId) override;

  private:
    std::weak_ptr<LocalMixerState> m_pState;
};

} // namespace vmxdeck::local_mixer
