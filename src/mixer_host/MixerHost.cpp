/**
 * @file MixerHost.cpp
 * @ingroup vmxdeck_mixer_host
 * @brief Shared mixer ownership and peak rate arbitration.
 */

/* ==== Application Includes ================================================ */
#include "PeakRateArbiter.h"
#include <vmxdeck/mixer_host/MixerHost.h>

/* ==== Standard Library Includes =========================================== */
#include <stdexcept>
#include <utility>

namespace vmxdeck::mixer_host
{

/* ==== Public Function Implementations ===================================== */

MixerHost::MixerHost
(
    std::shared_ptr<vmx::VolumeMixer> pMixer
)
: m_pMixer(std::move(pMixer))
{
    if (!m_pMixer)
    {
        throw std::invalid_argument("MixerHost needs a mixer");
    }
    m_pArbiter = std::make_shared<PeakRateArbiter>(m_pMixer);
}

MixerHost::~MixerHost() = default;

std::shared_ptr<MixerHost>
MixerHost::createSystem()
{
    return std::make_shared<MixerHost>(
        std::shared_ptr<vmx::VolumeMixer>(vmx::createVolumeMixer())
    );
}

std::shared_ptr<vmx::VolumeMixer>
MixerHost::mixer() const
{
    return m_pMixer;
}

PeakRateRequest
MixerHost::requestPeakPeriod
(
    std::chrono::milliseconds period
)
{
    const uint64_t id = m_pArbiter->add(period);
    return {m_pArbiter, id, period};
}

std::chrono::milliseconds
MixerHost::activePeakPeriod() const
{
    return m_pArbiter->active();
}

} // namespace vmxdeck::mixer_host
