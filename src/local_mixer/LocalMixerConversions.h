/**
 * @file LocalMixerConversions.h
 * @ingroup vmxdeck_local_mixer
 * @brief vmx enum to `vmxdeck::local_mixer` enum conversions.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/AudioDevice.h>
#include <vmx/AudioSession.h>
#include <vmxdeck/local_mixer/LocalMixerTypes.h>

namespace vmxdeck::local_mixer
{

/** @brief Maps a vmx device state. */
inline LocalDeviceState
toLocalDeviceState(
    vmx::AudioDevice::State state
)
{
    switch (state)
    {
        case vmx::AudioDevice::State::Active: return LocalDeviceState::Active;
        case vmx::AudioDevice::State::Disabled:
            return LocalDeviceState::Disabled;
        case vmx::AudioDevice::State::NotPresent:
            return LocalDeviceState::NotPresent;
        case vmx::AudioDevice::State::Unplugged:
            return LocalDeviceState::Unplugged;
        case vmx::AudioDevice::State::Unknown:
        default: return LocalDeviceState::Unknown;
    }
}

/** @brief Maps a vmx session state. */
inline LocalSessionState
toLocalSessionState(
    vmx::AudioSession::State state
)
{
    switch (state)
    {
        case vmx::AudioSession::State::Active: return LocalSessionState::Active;
        case vmx::AudioSession::State::Inactive:
            return LocalSessionState::Inactive;
        case vmx::AudioSession::State::Expired:
            return LocalSessionState::Expired;
        case vmx::AudioSession::State::Unknown:
        default: return LocalSessionState::Unknown;
    }
}

/** @brief Maps a vmx session control capability. */
inline LocalControlCapability
toLocalControlCapability(
    vmx::AudioSession::ControlCapability capability
)
{
    switch (capability)
    {
        case vmx::AudioSession::ControlCapability::Full:
            return LocalControlCapability::Full;
        case vmx::AudioSession::ControlCapability::PendingAuthorization:
            return LocalControlCapability::PendingAuthorization;
        case vmx::AudioSession::ControlCapability::Unsupported:
        default: return LocalControlCapability::Unsupported;
    }
}

} // namespace vmxdeck::local_mixer
