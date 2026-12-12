/**
 * @file PeakRateArbiter.cpp
 * @ingroup vmxdeck_mixer_host
 * @brief Peak rate arbitration across `vmxdeck::mixer_host::PeakRateRequest`s.
 */

/* ==== Application Includes ================================================ */
#include "PeakRateArbiter.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::mixer_host
{

/* ==== Public Function Implementations ===================================== */

PeakRateArbiter::PeakRateArbiter
(
    std::shared_ptr<vmx::VolumeMixer> pMixer
)
: m_pMixer(std::move(pMixer))
{
    const std::scoped_lock lock(m_mutex);
    m_pMixer->setPeakSamplingPeriod(m_active);
}

uint64_t
PeakRateArbiter::add
(
    std::chrono::milliseconds period
)
{
    const std::scoped_lock lock(m_mutex);
    const uint64_t         id = m_nextId++;
    m_requests.emplace(id, period);
    applyLocked();
    return id;
}

void
PeakRateArbiter::update
(
    uint64_t                  id,
    std::chrono::milliseconds period
)
{
    const std::scoped_lock lock(m_mutex);
    const auto             it = m_requests.find(id);
    if (it == m_requests.end())
    {
        return;
    }
    it->second = period;
    applyLocked();
}

void
PeakRateArbiter::remove
(
    uint64_t id
)
{
    const std::scoped_lock lock(m_mutex);
    if (m_requests.erase(id) > 0U)
    {
        applyLocked();
    }
}

std::chrono::milliseconds
PeakRateArbiter::active() const
{
    const std::scoped_lock lock(m_mutex);
    return m_active;
}

/* ==== Private Function Implementations ==================================== */

void
PeakRateArbiter::applyLocked()
{
    std::chrono::milliseconds shortest{0};
    for (const auto &[id, period] : m_requests)
    {
        (void)id;
        if ((period.count() > 0) &&
            ((shortest.count() == 0) || (period < shortest)))
        {
            shortest = period;
        }
    }
    if (shortest != m_active)
    {
        m_active = shortest;
        m_pMixer->setPeakSamplingPeriod(m_active);
    }
}

} // namespace vmxdeck::mixer_host
