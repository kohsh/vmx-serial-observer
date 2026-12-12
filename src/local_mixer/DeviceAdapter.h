/**
 * @file DeviceAdapter.h
 * @ingroup vmxdeck_local_mixer
 * @brief Forwards one `vmx::AudioDevice`'s changes to
 *        `vmxdeck::local_mixer::LocalMixerState`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/AudioDevice.h>

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <string>

namespace vmxdeck::local_mixer
{

class LocalMixerState;

/** @brief vmx device observer reporting into a weakly held state. */
class DeviceAdapter final : public vmx::AudioDevice::Observer
{
  public:
    DeviceAdapter(std::weak_ptr<LocalMixerState> pState, std::string deviceId);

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
    std::weak_ptr<LocalMixerState> m_pState;
    std::string                    m_deviceId;
};

} // namespace vmxdeck::local_mixer
