/**
 * @file AppCore.h
 * @brief The one object a native host app (macOS, Windows) binds to.
 *
 * @defgroup vmxdeck_app_core App Core (C++20)
 * @brief `vmxdeck::app_core::AppCore`: the shared mixer, the app UI's
 *        `vmxdeck::local_mixer::LocalMixerObserver` and the
 *        `vmxdeck::host_service::ClientHost`, behind one binding-friendly handle.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/app_core/AppSettings.h>
#include <vmxdeck/host_service/ClientHostStatus.h>
#include <vmxdeck/local_mixer/LocalMixerTypes.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vmxdeck::app_core
{

/**
 * @brief Everything a host app needs, behind a copyable handle.
 *
 * Shaped for language bindings: Swift's C++ interop cannot call
 * `std::function` or catch C++ exceptions, and C++/CLI is simplest with
 * plain values. So:
 * - copies share one core (the handle holds a `shared_ptr`), and an empty
 *   handle (`isValid()` false) answers every call harmlessly;
 * - nothing throws: failures come back as `false`, a status, or
 *   `lastError()`;
 * - the wake callback is a C function pointer with a context pointer.
 *
 * The wake fires (on a background thread) when mixer or client changes are
 * queued; the app then hops to its UI thread and calls `takeMixerEvents()` /
 * `takeClientEvents()`. Peaks are polled with `takePeaks()` at display rate.
 */
class AppCore
{
  public:
    /** @brief Called on a background thread when events are queued. */
    using WakeFn = void (*)(void *pContext);

    /** @brief An empty handle. */
    AppCore() = default;

    /**
     * @brief Creates a core on the system mixer, or on the synthetic mock
     *        mixer when @p bMockMixer is set. Returns an empty handle (and
     *        sets `lastCreateError()`) if the mixer cannot be created.
     */
    static AppCore create(bool bMockMixer) noexcept;

    /** @brief Why the last `create()` failed. */
    static std::string lastCreateError() noexcept;

    /** @brief True if this handle holds a core. */
    [[nodiscard]] bool isValid() const noexcept;

    // ---- Lifecycle ----

    /**
     * @brief Starts observing the mixer and the client sources in
     *        @p settings.
     * @return False if a source failed (see `lastError()`); the rest run.
     */
    bool start(const AppSettings &settings) noexcept;

    /** @brief Stops the sources and the mixer observer. */
    void stop() noexcept;

    /** @brief True between `start()` and `stop()`. */
    [[nodiscard]] bool isRunning() const noexcept;

    /**
     * @brief Applies new settings, restarting only the sources that changed.
     * @return False if a source failed (see `lastError()`).
     */
    bool applySettings(const AppSettings &settings) noexcept;

    /** @brief The settings last applied. */
    [[nodiscard]] AppSettings settings() const noexcept;

    /** @brief The last failure, for showing to the user. */
    [[nodiscard]] std::string lastError() const noexcept;

    /** @brief Sets (or, with null, clears) the wake callback. */
    void setWakeHandler(WakeFn pFn, void *pContext) noexcept;

    // ---- Mixer ----

    /** @brief The full mixer model. */
    [[nodiscard]] vmxdeck::local_mixer::LocalMixerSnapshot
    mixerSnapshot() const noexcept;
    /** @brief Mixer changes since the last call. */
    std::vector<vmxdeck::local_mixer::LocalMixerEvent>
    takeMixerEvents() noexcept;
    /** @brief The latest peak per device and session since the last call. */
    std::vector<vmxdeck::local_mixer::LocalPeak> takePeaks() noexcept;
    /** @brief Peak sampling for the UI; 0 stops it (e.g. panel closed). */
    void setPeakPeriodMs(uint32_t periodMs) noexcept;

    vmxdeck::local_mixer::LocalCommandStatus
    setDeviceVolume(const std::string &deviceId, float volume) noexcept;
    vmxdeck::local_mixer::LocalCommandStatus
    setDeviceMute(const std::string &deviceId, bool bMuted) noexcept;
    vmxdeck::local_mixer::LocalCommandStatus setSessionVolume(
        const std::string &deviceId,
        const std::string &sessionId,
        float              volume
    ) noexcept;
    vmxdeck::local_mixer::LocalCommandStatus setSessionMute(
        const std::string &deviceId,
        const std::string &sessionId,
        bool               bMuted
    ) noexcept;

    // ---- Clients ----

    /** @brief The client sources and connected clients. */
    [[nodiscard]] vmxdeck::host_service::ClientHostSnapshot
    clientSnapshot() const noexcept;
    /** @brief Client changes since the last call. */
    std::vector<vmxdeck::host_service::ClientHostEvent>
    takeClientEvents() noexcept;

  private:
    struct Impl;
    explicit AppCore(std::shared_ptr<Impl> pImpl);

    std::shared_ptr<Impl> m_pImpl;
};

} // namespace vmxdeck::app_core

/** @} */
