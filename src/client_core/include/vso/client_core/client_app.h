/**
 * @file client_app.h
 * @brief Application mode state machine, settings model, and input event reducer.
 *
 * @defgroup vso_client_app Client Application & Mode Controller
 * @ingroup vso_client_core
 * @brief Five-mode UI controller (Mixer List, Focus Big VU, Console Fader Bank, Settings,
 *        Link Diagnostics), rotary input reducer, read-only session guard, and display sleep.
 * @{
 */
#pragma once

#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Active UI screen / operating mode cycled by Encoder 2 pushbutton. */
typedef enum vso_app_mode
{
    VSO_APP_MODE_MIXER_LIST  = 0u, /**< Scrollable list of devices and sessions. */
    VSO_APP_MODE_FOCUS_VU    = 1u, /**< Full-screen big meter for selected item. */
    VSO_APP_MODE_FADER_BANK  = 2u, /**< 4-channel vertical console fader strips. */
    VSO_APP_MODE_SETTINGS    = 3u, /**< Local & protocol settings editor. */
    VSO_APP_MODE_DIAGNOSTICS = 4u, /**< Link & FreeRTOS telemetry dashboard. */
    VSO_APP_MODE_COUNT       = 5u
} vso_app_mode_t;

/** @brief Selectable rows inside `VSO_APP_MODE_SETTINGS`. */
typedef enum vso_setting_item
{
    VSO_SETTING_PEAK_RATE  = 0u, /**< Peak stream period: 20ms / 50ms / 100ms / Off. */
    VSO_SETTING_VOL_STEP   = 1u, /**< Volume detent step: 1% / 2% / 5%. */
    VSO_SETTING_BACKLIGHT  = 2u, /**< LCD backlight PWM brightness: 10% .. 100%. */
    VSO_SETTING_RESYNC     = 3u, /**< Trigger immediate VSO_MSG_REQUEST_SNAPSHOT. */
    VSO_SETTING_COUNT      = 4u
} vso_setting_item_t;

/** @brief Semantic input events posted by hardware encoders or emulated inputs. */
typedef enum vso_input_event_kind
{
    VSO_INPUT_NONE            = 0u,
    VSO_INPUT_NAV_DELTA       = 1u, /**< Encoder 1 turned (signed detent delta). */
    VSO_INPUT_VOL_DELTA       = 2u, /**< Encoder 2 turned (signed detent delta). */
    VSO_INPUT_MUTE_PRESS      = 3u, /**< Encoder 2 short press (mute / apply). */
    VSO_INPUT_MODE_PRESS      = 4u, /**< Encoder 1 short press (cycle mode). */
    VSO_INPUT_MODE_LONG_PRESS = 5u  /**< Encoder 1 long press (toggle display sleep). */
} vso_input_event_kind_t;

/** @brief Input event payload passed into `vso_client_app_handle_input()`. */
typedef struct vso_input_event
{
    vso_input_event_kind_t kind;
    int16_t                delta; /**< Signed detent delta for NAV_DELTA / VOL_DELTA. */
} vso_input_event_t;

/** @brief User-configurable runtime preferences. */
typedef struct vso_client_settings
{
    uint8_t peak_period_idx; /**< 0=20ms, 1=50ms, 2=100ms, 3=Off(0ms). */
    uint8_t vol_step_idx;    /**< 0=1%, 1=2%, 2=5%. */
    uint8_t backlight_pct;   /**< 10..100 in increments of 10. */
} vso_client_settings_t;

/** @brief Application UI controller state (separate from audio mirror). */
typedef struct vso_client_app
{
    vso_app_mode_t        mode;
    vso_client_settings_t settings;
    uint8_t               settings_cursor;  /**< Active row in Settings mode. */
    uint8_t               list_scroll_top;  /**< Top visible row in Mixer List. */
    uint8_t               fader_scroll_left;/**< Leftmost strip in Fader Bank. */
    uint8_t               diag_scroll;      /**< Page/scroll offset in Diagnostics. */
    bool                  display_sleeping; /**< True when dimmed/asleep via long-press. */
} vso_client_app_t;

/** @brief Side-effect hints returned by `vso_client_app_handle_input()`. */
typedef struct vso_client_app_actions
{
    bool    ui_dirty;                /**< True if display should redraw. */
    bool    full_redraw;             /**< True if mode/layout changed completely. */
    bool    backlight_changed;       /**< True if PWM backlight duty changed. */
    uint8_t effective_backlight_pct; /**< 0 when sleeping, else `settings.backlight_pct`. */
} vso_client_app_actions_t;

/** @brief Initializes application controller to default Mixer List mode and settings. */
void vso_client_app_init(vso_client_app_t *app);

/** @brief Returns the configured peak period in milliseconds (0 = Off). */
uint16_t vso_client_app_peak_period_ms(const vso_client_app_t *app);

/** @brief Returns the configured volume step per encoder detent in percent (1, 2, or 5). */
uint8_t vso_client_app_vol_step_pct(const vso_client_app_t *app);

/** @brief Returns the effective LCD backlight percentage (0 if sleeping). */
uint8_t vso_client_app_effective_backlight(const vso_client_app_t *app);

/**
 * @brief Processes one input event, mutating app state and emitting protocol commands.
 */
vso_client_app_actions_t vso_client_app_handle_input(
    vso_client_app_t        *app,
    vso_client_proto_t      *proto,
    const vso_input_event_t *event,
    uint32_t                 now_ms);

/** @brief Keeps list and fader-bank scroll windows centered around the current selection. */
void vso_client_app_sync_scroll(
    vso_client_app_t         *app,
    const vso_client_state_t *state);

/** @brief Human-readable short title for an application mode. */
const char *vso_app_mode_name(vso_app_mode_t mode);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_app */
