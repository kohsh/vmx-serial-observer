/**
 * @file MixerAdapter.cpp
 * @ingroup vmxdeck_local_mixer
 * @brief vmx mixer observer for `vmxdeck::local_mixer::LocalMixerState`.
 */

/* ==== Application Includes ================================================ */
#include "MixerAdapter.h"

#include "LocalMixerState.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::local_mixer
{

/* ==== Public Function Implementations ===================================== */

MixerAdapter::MixerAdapter
(
    std::weak_ptr<LocalMixerState> pState
)
: m_pState(std::move(pState))
{
}

void
MixerAdapter::onAudioDeviceAdded
(
    const std::string              &audioDeviceId,
    std::weak_ptr<vmx::AudioDevice> pAudioDevice
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->onDeviceAdded(audioDeviceId, pAudioDevice);
    }
}

void
MixerAdapter::onAudioDeviceRemoved
(
    const std::string &audioDeviceId
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->onDeviceRemoved(audioDeviceId);
    }
}

} // namespace vmxdeck::local_mixer
