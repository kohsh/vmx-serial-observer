/**
 * @file VmxBridgeSessionObserver.cpp
 * @brief `vmxdeck::server::VmxBridge::SessionObserver` forwarding implementation.
 */

/* ==== Application Includes ================================================ */
#include "VmxBridgeSessionObserver.h"
#include "VmxBridgeOwnerLink.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::server
{

/* ==== Public Function Implementations ===================================== */

VmxBridge::SessionObserver::SessionObserver
(
    std::shared_ptr<OwnerLink> pLink,
    uint16_t                   sessionHandle
)
: m_pLink(std::move(pLink)), m_sessionHandle(sessionHandle)
{
}

void
VmxBridge::SessionObserver::onNameChange
(
    std::string name
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onSessionNameChanged(m_sessionHandle, name); });
}

void
VmxBridge::SessionObserver::onIconPathChange
(
    std::string /*iconPath*/
)
{
}

void
VmxBridge::SessionObserver::onStateChange
(
    vmx::AudioSession::State state
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onSessionStateChanged(m_sessionHandle, state); });
}

void
VmxBridge::SessionObserver::onVolumeChange
(
    float volume
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onSessionVolumeChanged(m_sessionHandle, volume); });
}

void
VmxBridge::SessionObserver::onMuteChange
(
    bool bMuted
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onSessionMuteChanged(m_sessionHandle, bMuted); });
}

void
VmxBridge::SessionObserver::onPeakSample
(
    float peak
)
{
    m_pLink->call([&](VmxBridge &owner)
                  { owner.onSessionPeakSample(m_sessionHandle, peak); });
}

void
VmxBridge::SessionObserver::onControlCapabilityChange
(
    vmx::AudioSession::ControlCapability capability
)
{
    m_pLink->call(
        [&](VmxBridge &owner)
        {
            owner.onSessionControlCapabilityChanged(
                m_sessionHandle, capability
            );
        }
    );
}

} // namespace vmxdeck::server
