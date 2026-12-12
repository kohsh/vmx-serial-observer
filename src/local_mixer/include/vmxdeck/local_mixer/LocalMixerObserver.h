/**
 * @file LocalMixerObserver.h
 * @brief The native app UI's observer of the shared mixer.
 *
 * @defgroup vmxdeck_local_mixer Local Mixer Observer (C++20)
 * @brief UI-grade model of the shared `vmxdeck::mixer_host::MixerHost` mixer for
 * the native menu bar / tray apps: full names, icons and plain floats, read
 * through a pull API that suits language bindings and main-thread UIs.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/local_mixer/LocalMixerTypes.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/mixer_host/PeakRateRequest.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace vmxdeck::local_mixer
{

class LocalMixerState;

/**
 * @brief Observes the shared mixer and keeps a model a native UI can show and
 *        drive.
 *
 * It is one consumer of the `vmxdeck::mixer_host::MixerHost` among others (such as
 * one `vmxdeck::server::VmxBridge` per connected client); all of them see every
 * change, whoever made it.
 *
 * **Pull API.** The UI reads changes when it is ready instead of being called
 * back on vmx's thread:
 * - `snapshot()` returns the full current model (on start, or after a
 *   `LocalMixerEventKind::Resync`).
 * - `takeEvents()` returns the ordered changes since the last call, each
 *   carrying the complete new record.
 * - `takePeaks()` returns the latest level per device and session; poll it at
 *   display refresh rate.
 * - The optional wake callback says "something new is waiting". It runs on a
 *   vmx thread, so it should only schedule a drain on the UI's main thread.
 *   It fires once per batch: after a `take*()` call, the next change fires it
 *   again.
 *
 * Changes queue up only to `kMaxQueuedEvents`; past that the queue is replaced
 * by a single `Resync` event, so a UI that is not draining (panel closed)
 * never grows memory without bound.
 *
 * Thread-safe.
 */
class LocalMixerObserver
{
  public:
    /** @brief Called when events or peaks become available. */
    using WakeCallback = std::function<void()>;

    /** @brief Queue length past which events collapse into one `Resync`. */
    static constexpr size_t kMaxQueuedEvents = 1024U;

    /**
     * @brief Binds to @p pHost's mixer; nothing is observed until `start()`.
     * @param pHost The process's shared mixer host. Must not be null.
     */
    explicit LocalMixerObserver(
        std::shared_ptr<vmxdeck::mixer_host::MixerHost> pHost
    );
    ~LocalMixerObserver();

    LocalMixerObserver(const LocalMixerObserver &)            = delete;
    LocalMixerObserver &operator=(const LocalMixerObserver &) = delete;
    LocalMixerObserver(LocalMixerObserver &&)                 = delete;
    LocalMixerObserver &operator=(LocalMixerObserver &&)      = delete;

    /**
     * @brief Attaches to the mixer and queues a `DeviceAdded` / `SessionAdded`
     *        event for everything already present. Starts peak sampling if a
     *        peak period is set.
     */
    void start();

    /**
     * @brief Detaches from the mixer, withdraws the peak request and empties
     *        the model and queues.
     */
    void stop();

    /** @brief True between `start()` and `stop()`. */
    [[nodiscard]] bool isRunning() const;

    /**
     * @brief Sets the wake callback (null to clear).
     *
     * Blocks until any call of the previous callback already running on
     * another thread has returned, so its target may be destroyed afterwards.
     */
    void setWakeCallback(WakeCallback callback);

    /** @brief The full current model. */
    [[nodiscard]] LocalMixerSnapshot snapshot() const;

    /** @brief Takes the queued changes, oldest first. */
    [[nodiscard]] std::vector<LocalMixerEvent> takeEvents();

    /** @brief Takes the latest peak per device and session since last call. */
    [[nodiscard]] std::vector<LocalPeak> takePeaks();

    /**
     * @brief Sets how often peaks are wanted; 0 (the default) wants none.
     *
     * Applied through a `vmxdeck::mixer_host::PeakRateRequest` while running, so
     * the mixer samples at the fastest rate any consumer wants. Set it while
     * the meters are on screen and back to 0 when they are not.
     */
    void setPeakPeriod(std::chrono::milliseconds period);

    /** @brief Sets a device's volume (clamped to 0.0 to 1.0). */
    [[nodiscard]] LocalCommandStatus
    setDeviceVolume(const std::string &deviceId, float volume);

    /** @brief Mutes or unmutes a device. */
    [[nodiscard]] LocalCommandStatus
    setDeviceMute(const std::string &deviceId, bool bMuted);

    /** @brief Sets an app's volume (clamped to 0.0 to 1.0). */
    [[nodiscard]] LocalCommandStatus setSessionVolume(
        const std::string &deviceId,
        const std::string &sessionId,
        float              volume
    );

    /** @brief Mutes or unmutes an app. */
    [[nodiscard]] LocalCommandStatus setSessionMute(
        const std::string &deviceId,
        const std::string &sessionId,
        bool               bMuted
    );

  private:
    std::shared_ptr<vmxdeck::mixer_host::MixerHost> m_pHost;
    std::shared_ptr<LocalMixerState>                m_pState;

    mutable std::mutex        m_controlMutex; /**< Guards the rest. */
    bool                      m_bRunning = false;
    std::chrono::milliseconds m_peakPeriod{0};
    vmxdeck::mixer_host::PeakRateRequest m_peakRequest;
};

} // namespace vmxdeck::local_mixer

/** @} */ /* end of vmxdeck_local_mixer */
