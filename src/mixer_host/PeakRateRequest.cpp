/**
 * @file PeakRateRequest.cpp
 * @ingroup vmxdeck_mixer_host
 * @brief RAII peak rate request implementation.
 */

/* ==== Application Includes ================================================ */
#include "PeakRateArbiter.h"
#include <vmxdeck/mixer_host/PeakRateRequest.h>

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace vmxdeck::mixer_host
{

/* ==== Public Function Implementations ===================================== */

PeakRateRequest::PeakRateRequest
(
    std::weak_ptr<PeakRateArbiter> pArbiter,
    uint64_t                       id,
    std::chrono::milliseconds      period
)
: m_pArbiter(std::move(pArbiter)), m_id(id), m_period(period)
{
}

PeakRateRequest::~PeakRateRequest()
{
    reset();
}

PeakRateRequest::PeakRateRequest
(
    PeakRateRequest &&other
) noexcept
: m_pArbiter(std::move(other.m_pArbiter)), m_id(std::exchange(other.m_id, 0U)),
  m_period(std::exchange(other.m_period, std::chrono::milliseconds(0)))
{
}

PeakRateRequest &
PeakRateRequest::operator=
(
    PeakRateRequest &&other
) noexcept
{
    if (this != &other)
    {
        reset();
        m_pArbiter = std::move(other.m_pArbiter);
        m_id       = std::exchange(other.m_id, 0U);
        m_period = std::exchange(other.m_period, std::chrono::milliseconds(0));
    }
    return *this;
}

void
PeakRateRequest::update
(
    std::chrono::milliseconds period
)
{
    if (m_id == 0U)
    {
        return;
    }
    m_period = period;
    if (const auto pArbiter = m_pArbiter.lock())
    {
        pArbiter->update(m_id, period);
    }
}

void
PeakRateRequest::reset()
{
    if (m_id == 0U)
    {
        return;
    }
    if (const auto pArbiter = m_pArbiter.lock())
    {
        pArbiter->remove(m_id);
    }
    m_pArbiter.reset();
    m_id     = 0U;
    m_period = std::chrono::milliseconds(0);
}

std::chrono::milliseconds
PeakRateRequest::period() const
{
    return m_period;
}

bool
PeakRateRequest::isActive() const
{
    return (m_id != 0U) && !m_pArbiter.expired();
}

} // namespace vmxdeck::mixer_host
