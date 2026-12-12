/**
 * @file SessionAdapter.cpp
 * @ingroup vmxdeck_local_mixer
 * @brief vmx session observer for `vmxdeck::local_mixer::LocalMixerState`.
 */

/* ==== Application Includes ================================================ */
#include "SessionAdapter.h"

#include "LocalMixerConversions.h"
#include "LocalMixerState.h"

namespace vmxdeck::local_mixer
{

/* ==== Public Function Implementations ===================================== */

SessionAdapter::SessionAdapter
(
    std::weak_ptr<LocalMixerState>      pState,
    std::pair<std::string, std::string> key
)
: m_pState(std::move(pState)), m_key(std::move(key))
{
}

void
SessionAdapter::onNameChange
(
    std::string name
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateSession(
            m_key, [&name](LocalSession &s) { s.name = std::move(name); }
        );
    }
}

void
SessionAdapter::onIconPathChange
(
    std::string iconPath
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateSession(
            m_key,
            [&iconPath](LocalSession &s) { s.iconPath = std::move(iconPath); }
        );
    }
}

void
SessionAdapter::onStateChange
(
    vmx::AudioSession::State state
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateSession(
            m_key,
            [state](LocalSession &s) { s.state = toLocalSessionState(state); }
        );
    }
}

void
SessionAdapter::onVolumeChange
(
    float volume
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateSession(
            m_key, [volume](LocalSession &s) { s.volume = volume; }
        );
    }
}

void
SessionAdapter::onMuteChange
(
    bool bMuted
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateSession(
            m_key, [bMuted](LocalSession &s) { s.bIsMuted = bMuted; }
        );
    }
}

void
SessionAdapter::onPeakSample
(
    float peak
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->onSessionPeak(m_key, peak);
    }
}

void
SessionAdapter::onControlCapabilityChange
(
    vmx::AudioSession::ControlCapability capability
)
{
    if (const auto pState = m_pState.lock())
    {
        pState->updateSession(
            m_key, [capability](LocalSession &s)
            { s.controlCapability = toLocalControlCapability(capability); }
        );
    }
}

} // namespace vmxdeck::local_mixer
