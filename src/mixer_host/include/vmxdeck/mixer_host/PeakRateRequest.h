/**
 * @file PeakRateRequest.h
 * @ingroup vmxdeck_mixer_host
 * @brief A consumer's RAII request for peak samples from
 *        `vmxdeck::mixer_host::MixerHost`.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>
#include <memory>

namespace vmxdeck::mixer_host
{

class PeakRateArbiter;
class MixerHost;

/**
 * @brief One consumer's request for peak samples at a given period.
 *
 * Obtained from `MixerHost::requestPeakPeriod()`. While it is alive, the
 * mixer samples peaks at least this often; destroying it (or calling
 * `reset()`) withdraws the request. A period of 0 asks for no peaks. Move-only;
 * a moved-from request holds nothing. It never keeps the `MixerHost` alive:
 * once the host is gone, updating or destroying a request does nothing.
 */
class PeakRateRequest
{
  public:
    /** @brief An empty request that asks for nothing. */
    PeakRateRequest() = default;
    ~PeakRateRequest();

    PeakRateRequest(const PeakRateRequest &)            = delete;
    PeakRateRequest &operator=(const PeakRateRequest &) = delete;
    PeakRateRequest(PeakRateRequest &&other) noexcept;
    PeakRateRequest &operator=(PeakRateRequest &&other) noexcept;

    /**
     * @brief Changes the requested period (0 = no peaks needed).
     *
     * Does nothing on an empty request.
     */
    void update(std::chrono::milliseconds period);

    /** @brief Withdraws the request; it is empty afterwards. */
    void reset();

    /** @brief The period last requested (0 when empty). */
    [[nodiscard]] std::chrono::milliseconds period() const;

    /** @brief True if this request is registered with a host. */
    [[nodiscard]] bool isActive() const;

  private:
    friend class MixerHost;

    PeakRateRequest(
        std::weak_ptr<PeakRateArbiter> pArbiter,
        uint64_t                       id,
        std::chrono::milliseconds      period
    );

    std::weak_ptr<PeakRateArbiter> m_pArbiter;
    uint64_t                       m_id = 0U;
    std::chrono::milliseconds      m_period{0};
};

} // namespace vmxdeck::mixer_host
