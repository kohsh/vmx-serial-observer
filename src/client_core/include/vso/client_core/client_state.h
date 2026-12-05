/**
 * @file client_state.h
 * @brief Fixed-capacity, zero-allocation audio mixer state mirror for the embedded client.
 *
 * @defgroup vso_client_core Embedded Client Core (Portable C11)
 * @brief Zero-malloc C11 state mirror, protocol engine, application mode controller, and
 *        320x240 strip-buffered UI renderer compiled identically for STM32F411CE firmware
 *        and host GoogleTest suites.
 *
 * @defgroup vso_client_state Client Audio State Store
 * @ingroup vso_client_core
 * @brief Fixed-capacity device/session mirror, deterministic flattened navigation ordering,
 *        selection cursor persistence, and ballistic peak-hold dwell/decay.
 * @{
 */
#pragma once

#include <vso/wire_protocol/vmx_serial_if.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Maximum audio devices tracked simultaneously in static SRAM. */
#define VSO_CLIENT_MAX_DEVICES   (8u)

/** @brief Maximum audio sessions tracked simultaneously in static SRAM. */
#define VSO_CLIENT_MAX_SESSIONS  (24u)

/** @brief Maximum flattened navigable items (devices + sessions). */
#define VSO_CLIENT_MAX_ITEMS     (VSO_CLIENT_MAX_DEVICES + VSO_CLIENT_MAX_SESSIONS)

/** @brief Peak-hold dwell duration in milliseconds before smooth decay starts. */
#define VSO_CLIENT_PEAK_HOLD_MS  (450u)

/** @brief Snapshot of one audio output device in the client mirror. */
typedef struct vso_client_device
{
    uint16_t     handle;
    uint8_t      state;            /**< `vso_device_state_t`. */
    uint8_t      is_default;
    vso_uq1_15_t volume;
    uint8_t      is_muted;
    vso_uq1_15_t peak;             /**< Latest instantaneous peak sample. */
    vso_uq1_15_t peak_hold;        /**< Decaying peak-hold marker. */
    uint16_t     peak_hold_age_ms; /**< Dwell timer since last peak-hold rise. */
    uint8_t      name_len;
    char         name[VSO_MAX_NAME_LEN + 1u];
} vso_client_device_t;

/** @brief Snapshot of one audio session in the client mirror. */
typedef struct vso_client_session
{
    uint16_t     handle;
    uint16_t     device_handle;
    uint32_t     process_id;
    uint8_t      state;              /**< `vso_session_state_t`. */
    uint8_t      control_capability; /**< `vso_control_capability_t`. */
    uint8_t      is_system_sounds;
    vso_uq1_15_t volume;
    uint8_t      is_muted;
    vso_uq1_15_t peak;               /**< Latest instantaneous peak sample. */
    vso_uq1_15_t peak_hold;          /**< Decaying peak-hold marker. */
    uint16_t     peak_hold_age_ms;   /**< Dwell timer since last peak-hold rise. */
    uint8_t      name_len;
    char         name[VSO_MAX_NAME_LEN + 1u];
} vso_client_session_t;

/** @brief Reference to one row in the flattened navigable mixer list. */
typedef struct vso_client_item_ref
{
    bool     is_device; /**< True for a device row, false for a session row. */
    uint8_t  slot;      /**< Index into `devices[]` or `sessions[]`. */
    uint16_t handle;    /**< Protocol handle of the referenced device or session. */
} vso_client_item_ref_t;

/** @brief Complete fixed-capacity audio mixer mirror and selection cursor. */
typedef struct vso_client_state
{
    vso_client_device_t   devices[VSO_CLIENT_MAX_DEVICES];
    uint8_t               device_count;

    vso_client_session_t  sessions[VSO_CLIENT_MAX_SESSIONS];
    uint8_t               session_count;

    vso_client_item_ref_t items[VSO_CLIENT_MAX_ITEMS];
    uint8_t               item_count;

    bool                  has_selection;
    bool                  selected_is_device;
    uint16_t              selected_handle;
    uint8_t               selected_index;

    bool                  snapshot_in_progress;
    uint32_t              active_snapshot_id;
    uint32_t              completed_snapshots;
    uint32_t              revision; /**< Monotonic counter bumped on structural/value change. */
} vso_client_state_t;

/** @brief Zero-initializes a client audio state store. */
void vso_client_state_init(vso_client_state_t *state);

/** @brief Clears all devices, sessions, and selection while preserving revision monotonicity. */
void vso_client_state_clear(vso_client_state_t *state);

/**
 * @brief Applies a decoded server notification message to @p state.
 * @return true if the visible state changed (UI should be marked dirty).
 */
bool vso_client_state_apply_message(vso_client_state_t *state, const vso_message_t *msg);

/**
 * @brief Advances peak-hold dwell timers and smooth ballistic decay.
 * @param state Client state store.
 * @param dt_ms Elapsed milliseconds since last tick.
 * @return true if any peak-hold value changed.
 */
bool vso_client_state_tick_peaks(vso_client_state_t *state, uint32_t dt_ms);

/**
 * @brief Moves the flattened item selection cursor by @p delta (clamped to valid range).
 * @return true if the selected item changed.
 */
bool vso_client_state_move_selection(vso_client_state_t *state, int32_t delta);

/**
 * @brief Retrieves the currently selected item reference, if any.
 * @return true if a valid selection exists and was written to @p out_ref.
 */
bool vso_client_state_get_selected(
    const vso_client_state_t *state,
    vso_client_item_ref_t    *out_ref);

/** @brief Looks up a device slot by protocol handle (returns NULL if not found). */
vso_client_device_t *vso_client_state_find_device(
    vso_client_state_t *state,
    uint16_t            handle);

/** @brief Const lookup of a device slot by protocol handle (returns NULL if not found). */
const vso_client_device_t *vso_client_state_find_device_const(
    const vso_client_state_t *state,
    uint16_t                  handle);

/** @brief Looks up a session slot by protocol handle (returns NULL if not found). */
vso_client_session_t *vso_client_state_find_session(
    vso_client_state_t *state,
    uint16_t            handle);

/** @brief Const lookup of a session slot by protocol handle (returns NULL if not found). */
const vso_client_session_t *vso_client_state_find_session_const(
    const vso_client_state_t *state,
    uint16_t                  handle);

/** @brief Converts a `vso_uq1_15_t` volume/peak value to integer percentage [0, 100]. */
uint8_t vso_uq1_15_to_percent(vso_uq1_15_t value);

/** @brief Converts an integer percentage [0, 100] to `vso_uq1_15_t` with exact endpoints. */
vso_uq1_15_t vso_uq1_15_from_percent(uint8_t percent);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_state */
