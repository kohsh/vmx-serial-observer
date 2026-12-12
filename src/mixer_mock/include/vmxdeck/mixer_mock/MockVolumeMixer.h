/**
 * @file MockVolumeMixer.h
 * @brief Synthetic `vmx::VolumeMixer` with two devices and two sessions.
 *
 * @defgroup vmxdeck_mixer_mock Mock Volume Mixer (C++20)
 * @brief Synthetic `vmx::VolumeMixer` for running the host without audio
 * hardware: `server --mock-mixer`, tests and app previews.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmx/VolumeMixer.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace vmxdeck::mixer_mock
{

class MockAudioDevice;
class MockAudioSession;

/**
 * @brief Fake mixer exposing "Mock Speakers" (default, with "Mock Music" and
 *        "Mock Browser" sessions) and "Mock Headphones".
 *
 * A background thread animates every peak meter at the period requested via
 * `setPeakSamplingPeriod()`. Works on any OS and needs no audio hardware.
 */
class MockVolumeMixer final : public vmx::VolumeMixer
{
  public:
    MockVolumeMixer();
    ~MockVolumeMixer() override;

    MockVolumeMixer(const MockVolumeMixer &)            = delete;
    MockVolumeMixer &operator=(const MockVolumeMixer &) = delete;

    void setPeakSamplingPeriod(std::chrono::milliseconds period) override;

  private:
    void peakLoop();

    std::shared_ptr<MockAudioDevice>  m_pDev1;
    std::shared_ptr<MockAudioDevice>  m_pDev2;
    std::shared_ptr<MockAudioSession> m_pSess1;
    std::shared_ptr<MockAudioSession> m_pSess2;

    std::mutex                m_mutex;
    std::condition_variable   m_cv;
    bool                      m_bStopping = false;
    std::chrono::milliseconds m_period{0};
    std::thread               m_peakThread;
};

} // namespace vmxdeck::mixer_mock

/** @} */ /* end of vmxdeck_mixer_mock */
