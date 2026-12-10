/**
 * @file VmxBridgeSessionObserver.cpp
 * @brief `vso::server::VmxBridge::SessionObserver` forwarding implementation.
 */

/* ==== Application Includes ================================================ */
#include "VmxBridgeSessionObserver.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vso::server
{

/* ==== Public Function Implementations ===================================== */

VmxBridge::SessionObserver::SessionObserver
(
    VmxBridge *pOwner,
    uint16_t   sessionHandle
)
: m_pOwner(pOwner), m_sessionHandle(sessionHandle)
{
}

void
VmxBridge::SessionObserver::onNameChange
(
    std::string name
)
{
    m_pOwner->onSessionNameChanged(m_sessionHandle, name);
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
    m_pOwner->onSessionStateChanged(m_sessionHandle, state);
}

void
VmxBridge::SessionObserver::onVolumeChange
(
    float volume
)
{
    m_pOwner->onSessionVolumeChanged(m_sessionHandle, volume);
}

void
VmxBridge::SessionObserver::onMuteChange
(
    bool bMuted
)
{
    m_pOwner->onSessionMuteChanged(m_sessionHandle, bMuted);
}

void
VmxBridge::SessionObserver::onPeakSample
(
    float peak
)
{
    m_pOwner->onSessionPeakSample(m_sessionHandle, peak);
}

void
VmxBridge::SessionObserver::onControlCapabilityChange
(
    vmx::AudioSession::ControlCapability capability
)
{
    m_pOwner->onSessionControlCapabilityChanged(m_sessionHandle, capability);
}

} // namespace vso::server
