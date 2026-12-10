/**
 * @file client_app.h
 * @brief Application mode state machine, settings model, and input event
 *        reducer.
 *
 * @defgroup vso_client_app Client Application & Mode Controller
 * @ingroup vso_client_core
 * @brief Five-mode UI controller (Mixer List, Focus Big VU, Console Fader Bank,
 *        Settings, Link Diagnostics), rotary input reducer, read-only session
 *        guard, and display sleep.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Active UI screen / operating mode cycled by Encoder 1 pushbutton. */
typedef enum vsoAppMode
{
    /** @brief Scrollable list of devices and sessions. */
    VSO_APP_MODE_MIXER_LIST = 0U,
    /** @brief Full-screen big meter for selected item. */
    VSO_APP_MODE_FOCUS_VU = 1U,
    /** @brief 4-channel vertical console fader strips. */
    VSO_APP_MODE_FADER_BANK = 2U,
    /** @brief Local & protocol settings editor. */
    VSO_APP_MODE_SETTINGS = 3U,
    /** @brief Link & FreeRTOS telemetry dashboard. */
    VSO_APP_MODE_DIAGNOSTICS = 4U,
    VSO_APP_MODE_COUNT       = 5U,
} vsoAppMode_t;

/** @brief Selectable rows inside `VSO_APP_MODE_SETTINGS`. */
typedef enum vsoSettingItem
{
    /** @brief Peak stream period: 20ms / 50ms / 100ms / Off. */
    VSO_SETTING_PEAK_RATE = 0U,
    /** @brief Volume detent step: 1% / 2% / 5%. */
    VSO_SETTING_VOL_STEP = 1U,
    /** @brief LCD backlight PWM brightness: 10% .. 100%. */
    VSO_SETTING_BACKLIGHT = 2U,
    /** @brief Trigger immediate VSO_MSG_REQUEST_SNAPSHOT. */
    VSO_SETTING_RESYNC = 3U,
    VSO_SETTING_COUNT  = 4U,
} vsoSettingItem_t;

/** @brief Semantic input events posted by hardware encoders or emulation. */
typedef enum vsoInputEventKind
{
    VSO_INPUT_NONE = 0U,
    /** @brief Encoder 1 turned (signed detent delta). */
    VSO_INPUT_NAV_DELTA = 1U,
    /** @brief Encoder 2 turned (signed detent delta). */
    VSO_INPUT_VOL_DELTA = 2U,
    /** @brief Encoder 2 short press (mute / apply). */
    VSO_INPUT_MUTE_PRESS = 3U,
    /** @brief Encoder 1 short press (cycle mode). */
    VSO_INPUT_MODE_PRESS = 4U,
    /** @brief Encoder 1 long press (toggle display sleep). */
    VSO_INPUT_MODE_LONG_PRESS = 5U,
} vsoInputEventKind_t;

/** @brief Input event payload passed into `vsoClientAppHandleInput()`. */
typedef struct vsoInputEvent
{
    vsoInputEventKind_t kind;
    /** @brief Signed detent delta for NAV_DELTA / VOL_DELTA. */
    int16_t delta;
} vsoInputEvent_t;

/** @brief User-configurable runtime preferences. */
typedef struct vsoClientSettings
{
    /** @brief 0=20ms, 1=50ms, 2=100ms, 3=Off(0ms). */
    uint8_t peakPeriodIdx;
    /** @brief 0=1%, 1=2%, 2=5%. */
    uint8_t volStepIdx;
    /** @brief 10..100 in increments of 10. */
    uint8_t backlightPct;
} vsoClientSettings_t;

/** @brief Application UI controller state (separate from audio mirror). */
typedef struct vsoClientApp
{
    vsoAppMode_t        mode;
    vsoClientSettings_t settings;
    /** @brief Active row in Settings mode. */
    uint8_t settingsCursor;
    /** @brief Top visible row in Mixer List. */
    uint8_t listScrollTop;
    /** @brief Leftmost strip in Fader Bank. */
    uint8_t faderScrollLeft;
    /** @brief Page/scroll offset in Diagnostics. */
    uint8_t diagScroll;
    /** @brief Mixer List rows on screen; see `vsoClientAppSetViewport()`. */
    uint8_t listVisibleRows;
    /** @brief Fader Bank columns on screen; see `vsoClientAppSetViewport()`. */
    uint8_t faderVisibleCols;
    /** @brief True when dimmed/asleep via long-press. */
    bool bDisplaySleeping;
} vsoClientApp_t;

/** @brief Side-effect hints returned by `vsoClientAppHandleInput()`. */
typedef struct vsoClientAppActions
{
    /** @brief True if display should redraw. */
    bool bUiDirty;
    /** @brief True if mode/layout changed completely. */
    bool bFullRedraw;
    /** @brief True if PWM backlight duty changed. */
    bool bBacklightChanged;
    /** @brief 0 when sleeping, else `settings.backlightPct`. */
    uint8_t effectiveBacklightPct;
} vsoClientAppActions_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes application controller to default Mixer List mode and
 *        settings.
 *
 * The scroll viewport defaults to the 320x240 reference layout (5 Mixer List
 * rows, 4 Fader Bank columns); call @ref vsoClientAppSetViewport() for other
 * panels.
 */
void vsoClientAppInit(vsoClientApp_t *pApp);

/**
 * @brief Sets how many Mixer List rows and Fader Bank columns are on screen.
 *
 * @ref vsoClientAppSyncScroll() keeps the selection inside these windows.
 * Take the values from the UI layout (`vsoUiMixerListRows()`,
 * `vsoUiFaderBankColumns()`). Zero values are ignored.
 *
 * @param pApp      Application state to update.
 * @param listRows  Visible Mixer List rows.
 * @param faderCols Visible Fader Bank columns.
 */
void vsoClientAppSetViewport(
    vsoClientApp_t *pApp,
    uint8_t         listRows,
    uint8_t         faderCols
);

/** @brief Returns the configured peak period in milliseconds (0 = Off). */
uint16_t vsoClientAppPeakPeriodMs(const vsoClientApp_t *pApp);

/**
 * @brief Returns the configured volume step per encoder detent in percent
 *        (1, 2, or 5).
 */
uint8_t vsoClientAppVolStepPct(const vsoClientApp_t *pApp);

/** @brief Returns the effective LCD backlight percentage (0 if sleeping). */
uint8_t vsoClientAppEffectiveBacklight(const vsoClientApp_t *pApp);

/**
 * @brief Processes one input event, mutating app state and emitting protocol
 *        commands.
 */
vsoClientAppActions_t vsoClientAppHandleInput(
    vsoClientApp_t        *pApp,
    vsoClientProto_t      *pProto,
    const vsoInputEvent_t *pEvent,
    uint32_t               nowMs
);

/**
 * @brief Keeps list and fader-bank scroll windows centered around the current
 *        selection.
 */
void
vsoClientAppSyncScroll(vsoClientApp_t *pApp, const vsoClientState_t *pState);

/** @brief Human-readable short title for an application mode. */
const char *vsoAppModeName(vsoAppMode_t mode);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_app */
