/**
 * @file encoder.h
 * @brief Portable single-axis rotary encoder + debounced pushbutton driver.
 *
 * Each `vsoEncoderDev_t` instance represents one rotary encoder switch
 * (quadrature timer + pushbutton GPIO + semantic event mappings). Boards
 * instantiate as many `vsoEncoderDev_t` objects as needed inside their global
 * system object tree.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/client_hal/gpio.h>
#include <vso/client_hal/quad_timer.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ========================================================================== */
/* Defines                                                                    */
/* ========================================================================== */

/**
 * @brief Default quadrature counts per mechanical detent (4 for full-cycle EC11
 *        encoders).
 */
#define VSO_ENC_DEFAULT_COUNTS_PER_DETENT (4)

/**
 * @brief Default pushbutton debounce duration and long-press threshold in
 *        milliseconds.
 */
#define VSO_BTN_DEFAULT_DEBOUNCE_MS   (20U)
#define VSO_BTN_DEFAULT_LONG_PRESS_MS (700U)

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

/** @brief Hardware-level events emitted by a rotary encoder switch. */
typedef enum vsoEncoderEventKind
{
    /** @brief No event. */
    VSO_ENCODER_EVENT_NONE = 0,
    /** @brief Detent rotation (signed step count in `delta`). */
    VSO_ENCODER_EVENT_ROTATE,
    /** @brief Debounced short pushbutton press/release. */
    VSO_ENCODER_EVENT_SHORT_PRESS,
    /** @brief Debounced pushbutton held past `longPressMs`. */
    VSO_ENCODER_EVENT_LONG_PRESS,
} vsoEncoderEventKind_t;

/** @brief Single event produced by `vsoEncoderPoll()`. */
typedef struct vsoEncoderEvent
{
    /** @brief Event kind. */
    vsoEncoderEventKind_t kind;
    /** @brief Signed detent delta for `VSO_ENCODER_EVENT_ROTATE`. */
    int16_t delta;
} vsoEncoderEvent_t;

/** @brief Configuration for a single rotary encoder + pushbutton instance. */
typedef struct vsoEncoderConfig
{
    /** @brief Hardware timer config (used when `timer.pOps == NULL`). */
    const vsoHalQuadTimerConfig_t *pTimerCfg;
    /** @brief Optional hardware button GPIO config. */
    const vsoHalGpioConfig_t *pButtonCfg;
    /** @brief Optional pre-bound timer interface (for host mocks). */
    vsoHalQuadTimer_t timer;
    /** @brief Optional pre-bound button interface (for host mocks). */
    vsoHalGpio_t button;
    /** @brief Quadrature counts per detent (0 -> default 4). */
    int32_t countsPerDetent;
    /** @brief Debounce interval in ms (0 -> default 20). */
    uint32_t debounceMs;
    /** @brief Long-press hold threshold in ms (0 -> default 700). */
    uint32_t longPressMs;
    /** @brief True for pull-up active-low switches. */
    bool bButtonActiveLow;
    /** @brief True to emit `VSO_ENCODER_EVENT_LONG_PRESS`. */
    bool bEnableLongPress;
} vsoEncoderConfig_t;

/**
 * @brief Per-instance rotary encoder + debounced button device owning its HAL
 *        objects.
 */
typedef struct vsoEncoderDev
{
    /** @brief Owned 16-bit quadrature timer HAL object. */
    vsoHalQuadTimerObj_t timer;
    /** @brief Owned pushbutton GPIO HAL object. */
    vsoHalGpioObj_t button;
    int32_t         countsPerDetent;
    uint32_t        debounceMs;
    uint32_t        longPressMs;
    bool            bButtonActiveLow;
    bool            bEnableLongPress;

    uint16_t lastCnt;
    int32_t  accum;

    bool     bRawPrev;
    bool     bStablePressed;
    bool     bLongFired;
    uint32_t debounceElapsedMs;
    uint32_t holdMs;
    bool     bInitialized;
} vsoEncoderDev_t;

/* ========================================================================== */
/* Public Function Declarations                                               */
/* ========================================================================== */

/**
 * @brief Initializes an encoder device, zeros its quadrature counter, and
 *        starts counting.
 * @param pDev Encoder device instance pointer.
 * @param pCfg Encoder HAL bindings and behavior configuration.
 * @return true on success.
 */
bool vsoEncoderInit(vsoEncoderDev_t *pDev, const vsoEncoderConfig_t *pCfg);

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
size_t vsoEncoderPoll(vsoEncoderDev_t *pDev, uint32_t dtMs,
                      vsoEncoderEvent_t *pOutEvents, size_t maxEvents);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
