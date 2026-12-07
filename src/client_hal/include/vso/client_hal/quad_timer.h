/**
 * @file quad_timer.h
 * @brief Portable 16-bit hardware quadrature encoder timer HAL interface and
 *        factory.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vso/client_hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform quadrature timer
 *        instance.
 */
#define VSO_HAL_QUAD_TIMER_STORAGE_SIZE (96U)

/* ==== Types =============================================================== */

/** @brief Operations table for a 16-bit quadrature encoder timer peripheral. */
typedef struct vsoHalQuadTimerOps
{
    /** Starts quadrature counting. */
    bool (*start)(void *pCtx);
    /** Reads current 16-bit hardware counter. */
    uint16_t (*getCount)(void *pCtx);
    /** Writes 16-bit hardware counter. */
    void (*setCount)(void *pCtx, uint16_t count);
} vsoHalQuadTimerOps_t;

/** @brief Bound quadrature timer interface (vtable + backend context). */
typedef struct vsoHalQuadTimer
{
    /** Operations vtable. */
    const vsoHalQuadTimerOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vsoHalQuadTimer_t;

/**
 * @brief Caller-owned concrete quadrature timer HAL object
 *        (interface + opaque storage).
 */
typedef struct vsoHalQuadTimerObj
{
    /** Bound polymorphic interface. */
    vsoHalQuadTimer_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VSO_HAL_QUAD_TIMER_STORAGE_SIZE];
} vsoHalQuadTimerObj_t;

/**
 * @brief Platform-neutral configuration for a hardware quadrature encoder
 *        timer.
 */
typedef struct vsoHalQuadTimerConfig
{
    /** Hardware timer instance number (e.g. `3`, `4`). */
    uint8_t timerId;
    /** Input capture glitch filter [0..15]. */
    uint32_t       icFilter;
    vsoGpioAfPin_t pinA;
    vsoGpioAfPin_t pinB;
} vsoHalQuadTimerConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VSO_HAL_BACKEND`.
 */
bool vsoHalQuadTimerCreate(vsoHalQuadTimerObj_t          *pObj,
                           const vsoHalQuadTimerConfig_t *pCfg);

/** @brief Starts quadrature counting on a bound timer. */
static inline bool vsoHalQuadTimerStart(const vsoHalQuadTimer_t *pTimer)
{
    if (pTimer != NULL && pTimer->pOps != NULL && pTimer->pOps->start != NULL)
    {
        return pTimer->pOps->start(pTimer->pCtx);
    }
    return false;
}

/** @brief Reads the current 16-bit counter from a bound quadrature timer. */
static inline uint16_t vsoHalQuadTimerGetCount(const vsoHalQuadTimer_t *pTimer)
{
    if (pTimer != NULL && pTimer->pOps != NULL &&
        pTimer->pOps->getCount != NULL)
    {
        return pTimer->pOps->getCount(pTimer->pCtx);
    }
    return 0U;
}

/** @brief Sets the 16-bit counter on a bound quadrature timer. */
static inline void vsoHalQuadTimerSetCount(const vsoHalQuadTimer_t *pTimer,
                                           uint16_t                 count)
{
    if (pTimer != NULL && pTimer->pOps != NULL &&
        pTimer->pOps->setCount != NULL)
    {
        pTimer->pOps->setCount(pTimer->pCtx, count);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_hal */
