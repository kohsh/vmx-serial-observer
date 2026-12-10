/**
 * @file VmxBridgeMixerObserver.cpp
 * @brief `vso::server::VmxBridge::MixerObserver` forwarding implementation.
 */

/* ==== Application Includes ================================================ */
#include "VmxBridgeMixerObserver.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vso::server
{

/* ==== Public Function Implementations ===================================== */

VmxBridge::MixerObserver::MixerObserver
(
    VmxBridge *pOwner
)
: m_pOwner(pOwner)
{
}

void
VmxBridge::MixerObserver::onAudioDeviceAdded
(
    const std::string              &audioDeviceId,
    std::weak_ptr<vmx::AudioDevice> pAudioDevice
)
{
    m_pOwner->onDeviceAdded(audioDeviceId, std::move(pAudioDevice));
}

void
VmxBridge::MixerObserver::onAudioDeviceRemoved
(
    const std::string &audioDeviceId
)
{
    m_pOwner->onDeviceRemoved(audioDeviceId);
}

} // namespace vso::server
