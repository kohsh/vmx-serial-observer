/**
 * @file VmxDeckCore.h
 * @brief `VmxDeck::Bridge::VmxDeckCore`: `vmxdeck::app_core::AppCore` for .NET.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "VmxDeckTypes.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/app_core/AppCore.h>

namespace VmxDeck::Bridge
{

/**
 * @brief One `vmxdeck::app_core::AppCore` for the Windows app, in .NET types.
 *
 * It owns the core: disposing it (or, failing that, finalizing it) clears
 * the wake handler, stops the core and frees it. `Wake` is raised on a
 * background thread when mixer or client changes are queued; the app then
 * hops to its UI thread and calls `TakeMixerChanges()` /
 * `TakeClientChanges()` and re-reads the snapshots. Peaks are polled with
 * `TakePeaks()`. Nothing throws.
 */
public ref class VmxDeckCore sealed
{
  public:
    /**
     * @brief A core on the system mixer, or on the synthetic mock mixer
     *        when @p mockMixer is set; null (see `LastCreateError`) if the
     *        mixer cannot be created.
     */
    static VmxDeckCore ^Create(bool mockMixer);

    /** @brief Why the last `Create()` returned null. */
    static property System::String ^LastCreateError {
        System::String ^get();
    }

    ~VmxDeckCore();
    !VmxDeckCore();

    // ---- Lifecycle ----

    /** @brief Starts the mixer and the client sources in @p settings;
     *         false if a source failed (see `LastError`). */
    bool Start(Settings ^settings);

    /** @brief Stops the client sources and the mixer. */
    void Stop();

    /** @brief Applies new settings, restarting only the sources that
     *         changed; false if a source failed. */
    bool ApplySettings(Settings ^settings);

    /** @brief True between `Start()` and `Stop()`. */
    property bool IsRunning
    {
        bool get();
    }

    /** @brief The settings last applied. */
    property Settings ^CurrentSettings {
        Settings ^get();
    }

    /** @brief The last failure, for showing to the user; empty if none. */
    property System::String ^LastError {
        System::String ^get();
    }

    /** @brief Raised on a background thread when changes are queued. */
    event System::EventHandler ^Wake;

    // ---- Mixer ----

    /** @brief Every device and session. */
    MixerSnapshot ^GetMixerSnapshot();

    /** @brief Drains the queued mixer events; true if there were any. */
    bool TakeMixerChanges();

    /** @brief The latest peak per device and session since the last call. */
    System::Collections::Generic::List<Peak ^> ^TakePeaks();

    /** @brief Peak sampling for the UI; 0 stops it (flyout closed). */
    void SetPeakPeriodMs(unsigned int periodMs);

    CommandStatus SetDeviceVolume(System::String ^deviceId, float volume);
    CommandStatus SetDeviceMute(System::String ^deviceId, bool muted);
    CommandStatus SetSessionVolume(
        System::String ^deviceId,
        System::String ^sessionId,
        float            volume
    );
    CommandStatus SetSessionMute(
        System::String ^deviceId,
        System::String ^sessionId,
        bool             muted
    );

    // ---- Clients ----

    /** @brief The client sources and connected clients. */
    ClientSnapshot ^GetClientSnapshot();

    /** @brief Drains the queued client events; true if there were any. */
    bool TakeClientChanges();

  internal:
    /** @brief Raises `Wake`; called by the native wake handler. */
    void RaiseWake();

  private:
    explicit VmxDeckCore(vmxdeck::app_core::AppCore *pCore);

    vmxdeck::app_core::AppCore *m_pCore; /**< Owned; null once disposed. */
    System::IntPtr m_self; /**< Weak GCHandle to this, the wake context. */
};

} // namespace VmxDeck::Bridge
