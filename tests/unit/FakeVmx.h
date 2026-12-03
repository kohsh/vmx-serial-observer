#pragma once

#include <vmx/AudioDevice.h>
#include <vmx/AudioSession.h>
#include <vmx/VolumeMixer.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace vso::testing
{

class FakeAudioSession final : public vmx::AudioSession
{
public:
    FakeAudioSession(
        std::string       name,
        uint32_t          pid,
        float             volume     = 1.0f,
        bool              muted      = false,
        ControlCapability capability = ControlCapability::Full)
    {
        updateName(std::move(name));
        updateProcessId(pid);
        updateState(State::Active);
        updateVolume(volume);
        updateMute(muted);
        updateControlCapability(capability);
    }

    bool changeVolume(float volume) override
    {
        if (m_failBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateVolume(volume);
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        if (m_failBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateMute(bMuted);
        return true;
    }

    void setFailBackend(bool fail) { m_failBackend.store(fail, std::memory_order_release); }
    void emitName(std::string name) { updateName(std::move(name)); }
    void emitState(State state) { updateState(state); }
    void emitVolume(float volume) { updateVolume(volume); }
    void emitMute(bool muted) { updateMute(muted); }
    void emitPeak(float peak) { updatePeakSample(peak); }
    void emitControlCapability(ControlCapability cap) { updateControlCapability(cap); }

private:
    std::atomic<bool> m_failBackend{false};
};

class FakeAudioDevice final : public vmx::AudioDevice
{
public:
    FakeAudioDevice(
        std::string name,
        bool        isDefault = false,
        float       volume    = 0.8f,
        bool        muted     = false)
    {
        updateName(std::move(name));
        updateState(State::Active);
        updateDefault(isDefault);
        updateVolume(volume);
        updateMute(muted);
    }

    bool changeVolume(float volume) override
    {
        if (m_failBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateVolume(volume);
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        if (m_failBackend.load(std::memory_order_acquire))
        {
            return false;
        }
        updateMute(bMuted);
        return true;
    }

    void setFailBackend(bool fail) { m_failBackend.store(fail, std::memory_order_release); }
    void emitName(std::string name) { updateName(std::move(name)); }
    void emitState(State state) { updateState(state); }
    void emitDefault(bool isDef) { updateDefault(isDef); }
    void emitVolume(float volume) { updateVolume(volume); }
    void emitMute(bool muted) { updateMute(muted); }
    void emitPeak(float peak) { updatePeakSample(peak); }

    void addFakeSession(const std::string &sessionId, std::shared_ptr<FakeAudioSession> sess)
    {
        addSession(sessionId, std::move(sess));
    }

    void removeFakeSession(const std::string &sessionId)
    {
        removeSession(sessionId);
    }

private:
    std::atomic<bool> m_failBackend{false};
};

class FakeVolumeMixer final : public vmx::VolumeMixer
{
public:
    void setPeakSamplingPeriod(std::chrono::milliseconds period) override
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_peakPeriod = period;
            m_peakSetCount++;
        }
        m_cv.notify_all();
    }

    std::chrono::milliseconds lastPeakSamplingPeriod() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_peakPeriod;
    }

    bool waitPeakSamplingPeriod(
        std::chrono::milliseconds expected,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000)) const
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_for(lock, timeout, [&]() { return m_peakPeriod == expected; });
    }

    void addFakeDevice(const std::string &deviceId, std::shared_ptr<FakeAudioDevice> dev)
    {
        addDevice(deviceId, std::move(dev));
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
