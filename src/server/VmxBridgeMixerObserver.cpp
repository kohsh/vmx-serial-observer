/**
 * @file VmxBridgeMixerObserver.cpp
 * @brief `vmxdeck::server::VmxBridge::MixerObserver` forwarding implementation.
 */

/* ==== Application Includes ================================================ */
#include "VmxBridgeMixerObserver.h"
#include "VmxBridgeOwnerLink.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::server
{

/* ==== Public Function Implementations ===================================== */

VmxBridge::MixerObserver::MixerObserver
(
    std::shared_ptr<OwnerLink> pLink
)
: m_pLink(std::move(pLink))
{
}

void
VmxBridge::MixerObserver::onAudioDeviceAdded
(
    const std::string              &audioDeviceId,
    std::weak_ptr<vmx::AudioDevice> pAudioDevice
)
{
    m_pLink->call(
        [&](VmxBridge &owner)
        { owner.onDeviceAdded(audioDeviceId, std::move(pAudioDevice)); }
    );
}

void
VmxBridge::MixerObserver::onAudioDeviceRemoved
(
    const std::string &audioDeviceId
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onDeviceRemoved(audioDeviceId); });
}

} // namespace vmxdeck::server
