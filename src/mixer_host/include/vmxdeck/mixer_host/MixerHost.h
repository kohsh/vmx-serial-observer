/**
 * @file MixerHost.h
 * @brief Owner of the process's single `vmx::VolumeMixer` and arbiter of its
 *        peak sampling rate.
 *
 * @defgroup vmxdeck_mixer_host Mixer Host (C++20)
 * @brief One shared `vmx::VolumeMixer` per process, observed by any number of
 * consumers (the app UI, one `vmxdeck::server::VmxBridge` per client), with the
 * mixer-wide peak sampling rate arbitrated between them.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/VolumeMixer.h>
#include <vmxdeck/mixer_host/PeakRateRequest.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <memory>

namespace vmxdeck::mixer_host
{

class PeakRateArbiter;

/**
 * @brief Owns the process's single `vmx::VolumeMixer` and arbitrates its peak
 *        sampling rate.
 *
 * On macOS every `vmx::VolumeMixer` creates its own CoreAudio process tap per
 * app, so a process must create exactly one and share it. Every consumer adds
 * its own vmx observers to `mixer()`, and asks for peaks with
 * `requestPeakPeriod()` instead of calling `setPeakSamplingPeriod()` itself.
 * The mixer then samples at the shortest non-zero period requested, and stops
 * sampling (period 0) when no request wants peaks.
 *
 * Thread-safe.
 */
class MixerHost
{
  public:
    /**
     * @brief Takes the mixer to share and sets its peak sampling to 0 until a
     *        consumer asks for peaks.
     * @param pMixer The mixer, e.g. from `vmx::createVolumeMixer()` or a
     *        `vmxdeck::mixer_mock::MockVolumeMixer`. Must not be null.
     */
    explicit MixerHost(std::shared_ptr<vmx::VolumeMixer> pMixer);
    ~MixerHost();

    MixerHost(const MixerHost &)            = delete;
    MixerHost &operator=(const MixerHost &) = delete;
    MixerHost(MixerHost &&)                 = delete;
    MixerHost &operator=(MixerHost &&)      = delete;

    /** @brief A host around the platform mixer from `vmx::createVolumeMixer()`. */
    [[nodiscard]] static std::shared_ptr<MixerHost> createSystem();

    /** @brief The shared mixer, for adding observers and reading state. */
    [[nodiscard]] std::shared_ptr<vmx::VolumeMixer> mixer() const;

    /**
     * @brief Registers a peak rate request.
     * @param period Wanted sampling period; 0 registers a request that wants
     *        no peaks yet (see `PeakRateRequest::update()`).
     */
    [[nodiscard]] PeakRateRequest
    requestPeakPeriod(std::chrono::milliseconds period);

    /** @brief The period currently applied to the mixer (0 = sampling off). */
    [[nodiscard]] std::chrono::milliseconds activePeakPeriod() const;

  private:
    std::shared_ptr<vmx::VolumeMixer> m_pMixer;
    std::shared_ptr<PeakRateArbiter>  m_pArbiter;
};

} // namespace vmxdeck::mixer_host

/** @} */ /* end of vmxdeck_mixer_host */
