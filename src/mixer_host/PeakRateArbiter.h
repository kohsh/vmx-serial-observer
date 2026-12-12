/**
 * @file PeakRateArbiter.h
 * @ingroup vmxdeck_mixer_host
 * @brief Shared state behind `vmxdeck::mixer_host::MixerHost` peak rate requests.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/VolumeMixer.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>

namespace vmxdeck::mixer_host
{

/**
 * @brief Keeps every live peak rate request and applies the shortest non-zero
 *        one to the mixer.
 *
 * The mixer is only called when the effective period changes, under the
 * arbiter's lock, so concurrent updates reach the mixer in the order they
 * were decided.
 */
class PeakRateArbiter
{
  public:
    explicit PeakRateArbiter(std::shared_ptr<vmx::VolumeMixer> pMixer);

    /** @brief Registers a request and returns its id. */
    uint64_t add(std::chrono::milliseconds period);

    /** @brief Changes a request's period; unknown ids are ignored. */
    void update(uint64_t id, std::chrono::milliseconds period);

    /** @brief Withdraws a request; unknown ids are ignored. */
    void remove(uint64_t id);

    /** @brief The period currently applied to the mixer. */
    [[nodiscard]] std::chrono::milliseconds active() const;

  private:
    void applyLocked();

    std::shared_ptr<vmx::VolumeMixer>             m_pMixer;
    mutable std::mutex                            m_mutex;
    std::map<uint64_t, std::chrono::milliseconds> m_requests;
    uint64_t                                      m_nextId = 1U;
    std::chrono::milliseconds                     m_active{0};
};

} // namespace vmxdeck::mixer_host
