/**
 * @file FakeVmx.h
 * @brief Deterministic in-memory VMX fakes for host unit tests.
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vmx/AudioDevice.h>
#include <vmx/AudioSession.h>
#include <vmx/VolumeMixer.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace vso::testing
{

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

class FakeAudioSession final : public vmx::AudioSession
{
  public:
    FakeAudioSession(std::string name, uint32_t pid, float volume = 1.0F,
                     bool              bMuted     = false,
                     ControlCapability capability = ControlCapability::Full)
    {
        updateName(std::move(name));
        updateProcessId(pid);
        updateState(State::Active);
        updateVolume(volume);
        updateMute(bMuted);
        updateControlCapability(capability);
    }

    bool changeVolume(float volume) override
    {
        if (m_bFailBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateVolume(volume);
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        if (m_bFailBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateMute(bMuted);
        return true;
    }

    void setFailBackend(bool bFail)
    {
        m_bFailBackend.store(bFail, std::memory_order_release);
    }

    void emitName(std::string name)
    {
        updateName(std::move(name));
    }

    void emitState(State state)
    {
        updateState(state);
    }

    void emitVolume(float volume)
    {
        updateVolume(volume);
    }

    void emitMute(bool bMuted)
    {
        updateMute(bMuted);
    }

    void emitPeak(float peak)
    {
        updatePeakSample(peak);
    }

    void emitControlCapability(ControlCapability cap)
    {
        updateControlCapability(cap);
    }

  private:
    std::atomic<bool> m_bFailBackend{false};
};

class FakeAudioDevice final : public vmx::AudioDevice
{
  public:
    explicit FakeAudioDevice(std::string name, bool bIsDefault = false,
                             float volume = 0.8F, bool bMuted = false)
    {
        updateName(std::move(name));
        updateState(State::Active);
        updateDefault(bIsDefault);
        updateVolume(volume);
        updateMute(bMuted);
    }

    bool changeVolume(float volume) override
    {
        if (m_bFailBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateVolume(volume);
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        if (m_bFailBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateMute(bMuted);
        return true;
    }

    void setFailBackend(bool bFail)
    {
        m_bFailBackend.store(bFail, std::memory_order_release);
    }

    void emitName(std::string name)
    {
        updateName(std::move(name));
    }

    void emitState(State state)
    {
        updateState(state);
    }

    void emitDefault(bool bIsDefault)
    {
        updateDefault(bIsDefault);
    }

    void emitVolume(float volume)
    {
        updateVolume(volume);
    }

    void emitMute(bool bMuted)
    {
        updateMute(bMuted);
    }

    void emitPeak(float peak)
    {
        updatePeakSample(peak);
    }

    void addFakeSession(const std::string                &sessionId,
                        std::shared_ptr<FakeAudioSession> pSession)
    {
        addSession(sessionId, std::move(pSession));
    }

    void removeFakeSession(const std::string &sessionId)
    {
        removeSession(sessionId);
    }

  private:
    std::atomic<bool> m_bFailBackend{false};
};

class FakeVolumeMixer final : public vmx::VolumeMixer
{
  public:
    void setPeakSamplingPeriod(std::chrono::milliseconds period) override
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_peakPeriod = period;
            m_peakSetCount++;
        }
        m_cv.notify_all();
    }

    [[nodiscard]] std::chrono::milliseconds lastPeakSamplingPeriod() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_peakPeriod;
    }

    [[nodiscard]] bool
    waitPeakSamplingPeriod(std::chrono::milliseconds expected,
                           std::chrono::milliseconds timeout =
                               std::chrono::milliseconds(2000)) const
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_for(lock, timeout, [this, expected]
                             { return m_peakPeriod == expected; });
    }

    void addFakeDevice(const std::string               &deviceId,
                       std::shared_ptr<FakeAudioDevice> pDevice)
    {
        addDevice(deviceId, std::move(pDevice));
    }

    void removeFakeDevice(const std::string &deviceId)
    {
        removeDevice(deviceId);
    }

  private:
    mutable std::mutex              m_mutex;
    mutable std::condition_variable m_cv;
    std::chrono::milliseconds       m_peakPeriod{0};
    int                             m_peakSetCount = 0;
};

} // namespace vso::testing
