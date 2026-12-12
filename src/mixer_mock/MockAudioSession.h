/**
 * @file MockAudioSession.h
 * @ingroup vmxdeck_mixer_mock
 * @brief Synthetic `vmx::AudioSession` used by `server --mock-mixer`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/AudioSession.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>

namespace vmxdeck::mixer_mock
{

/**
 * @brief Fully controllable fake audio session whose peak meter follows a
 *        sine wave scaled by its volume.
 */
class MockAudioSession final : public vmx::AudioSession
{
  public:
    MockAudioSession(std::string name, uint32_t pid, float vol, bool bMuted);

    bool changeVolume(float volume) override;
    bool changeMute(bool bMuted) override;

    /** @brief Publishes a new peak sample for animation phase @p phase. */
    void tickPeak(float phase);
};

} // namespace vmxdeck::mixer_mock
