/**
 * @file client_state.h
 * @brief Fixed-capacity, zero-allocation audio mixer state mirror for the
 *        embedded client.
 *
 * @defgroup vmxdeck_client_core Embedded Client Core (Portable C11)
 * @brief Zero-malloc C11 state mirror, protocol engine, application mode
 *        controller, and 320x240 strip-buffered UI renderer compiled
 *        identically for STM32F411CE firmware and host GoogleTest suites.
 *
 * @defgroup vmxdeck_client_state Client Audio State Store
 * @ingroup vmxdeck_client_core
 * @brief Fixed-capacity device/session mirror, deterministic flattened
 *        navigation ordering, selection cursor persistence, and ballistic
 *        peak-hold dwell/decay.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vmxdeck/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Maximum audio devices tracked simultaneously in static SRAM. */
#define VMXDECK_CLIENT_MAX_DEVICES (8U)

/** @brief Maximum audio sessions tracked simultaneously in static SRAM. */
#define VMXDECK_CLIENT_MAX_SESSIONS (24U)

/** @brief Maximum flattened navigable items (devices + sessions). */
#define VMXDECK_CLIENT_MAX_ITEMS                                               \
    (VMXDECK_CLIENT_MAX_DEVICES + VMXDECK_CLIENT_MAX_SESSIONS)

/** @brief Peak-hold dwell duration in ms before smooth decay starts. */
#define VMXDECK_CLIENT_PEAK_HOLD_MS (450U)

/* ==== Types =============================================================== */

/** @brief Snapshot of one audio output device in the client mirror. */
typedef struct vmxDeckClientDevice
{
    uint16_t handle;
    /** @brief `vmxDeckDeviceState_t`. */
    uint8_t        state;
    uint8_t        bIsDefault;
    vmxDeckUq115_t volume;
    uint8_t        bIsMuted;
    /** @brief Latest instantaneous peak sample. */
    vmxDeckUq115_t peak;
    /** @brief Decaying peak-hold marker. */
    vmxDeckUq115_t peakHold;
    /** @brief Dwell timer since last peak-hold rise. */
    uint16_t peakHoldAgeMs;
    uint8_t  nameLen;
    char     name[VMXDECK_MAX_NAME_LEN + 1U];
} vmxDeckClientDevice_t;

/** @brief Snapshot of one audio session in the client mirror. */
typedef struct vmxDeckClientSession
{
    uint16_t handle;
    uint16_t deviceHandle;
    uint32_t processId;
    /** @brief `vmxDeckSessionState_t`. */
    uint8_t state;
    /** @brief `vmxDeckControlCapability_t`. */
    uint8_t        controlCapability;
    uint8_t        bIsSystemSounds;
    vmxDeckUq115_t volume;
    uint8_t        bIsMuted;
    /** @brief Latest instantaneous peak sample. */
    vmxDeckUq115_t peak;
    /** @brief Decaying peak-hold marker. */
    vmxDeckUq115_t peakHold;
    /** @brief Dwell timer since last peak-hold rise. */
    uint16_t peakHoldAgeMs;
    uint8_t  nameLen;
    char     name[VMXDECK_MAX_NAME_LEN + 1U];
} vmxDeckClientSession_t;

/** @brief Reference to one row in the flattened navigable mixer list. */
typedef struct vmxDeckClientItemRef
{
    /** @brief True for a device row, false for a session row. */
    bool bIsDevice;
    /** @brief Index into `devices[]` or `sessions[]`. */
    uint8_t slot;
    /** @brief Protocol handle of the referenced device or session. */
    uint16_t handle;
} vmxDeckClientItemRef_t;

/** @brief Complete fixed-capacity audio mixer mirror and selection cursor. */
typedef struct vmxDeckClientState
{
    vmxDeckClientDevice_t devices[VMXDECK_CLIENT_MAX_DEVICES];
    uint8_t               deviceCount;

    vmxDeckClientSession_t sessions[VMXDECK_CLIENT_MAX_SESSIONS];
    uint8_t                sessionCount;

    vmxDeckClientItemRef_t items[VMXDECK_CLIENT_MAX_ITEMS];
    uint8_t                itemCount;

    bool     bHasSelection;
    bool     bSelectedIsDevice;
    uint16_t selectedHandle;
    uint8_t  selectedIndex;

    bool     bSnapshotInProgress;
    uint32_t activeSnapshotId;
    uint32_t completedSnapshots;
    /** @brief Monotonic counter bumped on structural/value change. */
    uint32_t revision;
} vmxDeckClientState_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Zero-initializes a client audio state store. */
void vmxDeckClientStateInit(vmxDeckClientState_t *pState);

/**
 * @brief Clears all devices, sessions, and selection while preserving revision
 *        monotonicity.
 */
void vmxDeckClientStateClear(vmxDeckClientState_t *pState);

/**
 * @brief Applies a decoded server notification message to @p pState.
 * @return true if the visible state changed (UI should be marked dirty).
 */
bool vmxDeckClientStateApplyMessage(
    vmxDeckClientState_t   *pState,
    const vmxDeckMessage_t *pMsg
);

/**
 * @brief Advances peak-hold dwell timers and smooth ballistic decay.
 * @param pState Client state store.
 * @param dtMs   Elapsed milliseconds since last tick.
 * @return true if any peak-hold value changed.
 */
bool vmxDeckClientStateTickPeaks(vmxDeckClientState_t *pState, uint32_t dtMs);

/**
 * @brief Moves the flattened item selection cursor by @p delta (clamped to
 *        valid range).
 * @return true if the selected item changed.
 */
bool
vmxDeckClientStateMoveSelection(vmxDeckClientState_t *pState, int32_t delta);

/**
 * @brief Retrieves the currently selected item reference, if any.
 * @return true if a valid selection exists and was written to @p pOutRef.
 */
bool vmxDeckClientStateGetSelected(
    const vmxDeckClientState_t *pState,
    vmxDeckClientItemRef_t     *pOutRef
);

/**
 * @brief Looks up a device slot by protocol handle (returns NULL if not found).
 */
vmxDeckClientDevice_t *
vmxDeckClientStateFindDevice(vmxDeckClientState_t *pState, uint16_t handle);

/**
 * @brief Const lookup of a device slot by protocol handle (returns NULL if not
 *        found).
 */
const vmxDeckClientDevice_t *vmxDeckClientStateFindDeviceConst(
    const vmxDeckClientState_t *pState,
    uint16_t                    handle
);

/**
 * @brief Looks up a session slot by protocol handle (returns NULL if not
 *        found).
 */
vmxDeckClientSession_t *
vmxDeckClientStateFindSession(vmxDeckClientState_t *pState, uint16_t handle);

/**
 * @brief Const lookup of a session slot by protocol handle (returns NULL if not
 *        found).
 */
const vmxDeckClientSession_t *vmxDeckClientStateFindSessionConst(
    const vmxDeckClientState_t *pState,
    uint16_t                    handle
);

/**
 * @brief Converts a `vmxDeckUq115_t` volume/peak value to integer percentage
 *        [0, 100].
 */
uint8_t vmxDeckUq115ToPercent(vmxDeckUq115_t value);

/**
 * @brief Converts an integer percentage [0, 100] to `vmxDeckUq115_t` with exact
 *        endpoints.
 */
vmxDeckUq115_t vmxDeckUq115FromPercent(uint8_t percent);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_state */
