/**
 * @file SessionAdapter.h
 * @ingroup vmxdeck_local_mixer
 * @brief Forwards one `vmx::AudioSession`'s changes to
 *        `vmxdeck::local_mixer::LocalMixerState`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/AudioSession.h>

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <string>
#include <utility>

namespace vmxdeck::local_mixer
{

class LocalMixerState;

/** @brief vmx session observer reporting into a weakly held state. */
class SessionAdapter final : public vmx::AudioSession::Observer
{
  public:
    SessionAdapter(
        std::weak_ptr<LocalMixerState>      pState,
        std::pair<std::string, std::string> key
    );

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
    std::weak_ptr<LocalMixerState>      m_pState;
    std::pair<std::string, std::string> m_key; /**< Device id, session id. */
};

} // namespace vmxdeck::local_mixer
