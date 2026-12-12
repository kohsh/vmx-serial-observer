/**
 * @file encoder.h
 * @brief Portable single-axis rotary encoder + debounced pushbutton driver.
 *
 * Each `vmxDeckEncoderDev_t` instance represents one rotary encoder switch
 * (quadrature timer + pushbutton GPIO + semantic event mappings). Boards
 * instantiate as many `vmxDeckEncoderDev_t` objects as needed inside their global
 * system object tree.
 *
 * @addtogroup vmxdeck_client_drivers
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_hal/gpio.h>
#include <vmxdeck/client_hal/quad_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Default quadrature counts per mechanical detent (4 for full-cycle EC11
 *        encoders).
 */
#define VMXDECK_ENC_DEFAULT_COUNTS_PER_DETENT (4)

/**
 * @brief Default pushbutton debounce duration and long-press threshold in
 *        milliseconds.
 */
#define VMXDECK_BTN_DEFAULT_DEBOUNCE_MS   (20U)
#define VMXDECK_BTN_DEFAULT_LONG_PRESS_MS (700U)

/* ==== Types =============================================================== */

/** @brief Hardware-level events emitted by a rotary encoder switch. */
typedef enum vmxDeckEncoderEventKind
{
    /** @brief No event. */
    VMXDECK_ENCODER_EVENT_NONE = 0,
    /** @brief Detent rotation (signed step count in `delta`). */
    VMXDECK_ENCODER_EVENT_ROTATE,
    /** @brief Debounced short pushbutton press/release. */
    VMXDECK_ENCODER_EVENT_SHORT_PRESS,
    /** @brief Debounced pushbutton held past `longPressMs`. */
    VMXDECK_ENCODER_EVENT_LONG_PRESS,
} vmxDeckEncoderEventKind_t;

/** @brief Single event produced by `vmxDeckEncoderPoll()`. */
typedef struct vmxDeckEncoderEvent
{
    /** @brief Event kind. */
    vmxDeckEncoderEventKind_t kind;
    /** @brief Signed detent delta for `VMXDECK_ENCODER_EVENT_ROTATE`. */
    int16_t delta;
} vmxDeckEncoderEvent_t;

/** @brief Configuration for a single rotary encoder + pushbutton instance. */
typedef struct vmxDeckEncoderConfig
{
    /** @brief Hardware timer config (used when `timer.pOps == NULL`). */
    const vmxDeckHalQuadTimerConfig_t *pTimerCfg;
    /** @brief Optional hardware button GPIO config. */
    const vmxDeckHalGpioConfig_t *pButtonCfg;
    /** @brief Optional pre-bound timer interface (for host mocks). */
    vmxDeckHalQuadTimer_t timer;
    /** @brief Optional pre-bound button interface (for host mocks). */
    vmxDeckHalGpio_t button;
    /** @brief Quadrature counts per detent (0 -> default 4). */
    int32_t countsPerDetent;
    /** @brief Debounce interval in ms (0 -> default 20). */
    uint32_t debounceMs;
    /** @brief Long-press hold threshold in ms (0 -> default 700). */
    uint32_t longPressMs;
    /** @brief True for pull-up active-low switches. */
    bool bButtonActiveLow;
    /** @brief True to emit `VMXDECK_ENCODER_EVENT_LONG_PRESS`. */
    bool bEnableLongPress;
} vmxDeckEncoderConfig_t;

/**
 * @brief Per-instance rotary encoder + debounced button device owning its HAL
 *        objects.
 */
typedef struct vmxDeckEncoderDev
{
    /** @brief Owned 16-bit quadrature timer HAL object. */
    vmxDeckHalQuadTimerObj_t timer;
    /** @brief Owned pushbutton GPIO HAL object. */
    vmxDeckHalGpioObj_t button;
    int32_t             countsPerDetent;
    uint32_t            debounceMs;
    uint32_t            longPressMs;
    bool                bButtonActiveLow;
    bool                bEnableLongPress;

    uint16_t lastCnt;
    int32_t  accum;

    bool     bRawPrev;
    bool     bStablePressed;
    bool     bLongFired;
    uint32_t debounceElapsedMs;
    uint32_t holdMs;
    bool     bInitialized;
} vmxDeckEncoderDev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes an encoder device, zeros its quadrature counter, and
 *        starts counting.
 * @param pDev Encoder device instance pointer.
 * @param pCfg Encoder HAL bindings and behavior configuration.
 * @return true on success.
 */
bool vmxDeckEncoderInit(
    vmxDeckEncoderDev_t          *pDev,
    const vmxDeckEncoderConfig_t *pCfg
);

/**
 * @brief Polls one encoder's quadrature axis and pushbutton, appending hardware
 *        events.
 *
 * @param pDev       Encoder device instance pointer.
 * @param dtMs       Elapsed milliseconds since previous poll.
 * @param pOutEvents Destination event array.
 * @param maxEvents  Capacity of @p pOutEvents.
 * @return Number of events written to @p pOutEvents.
 */
size_t vmxDeckEncoderPoll(
    vmxDeckEncoderDev_t   *pDev,
    uint32_t               dtMs,
    vmxDeckEncoderEvent_t *pOutEvents,
    size_t                 maxEvents
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_drivers */
