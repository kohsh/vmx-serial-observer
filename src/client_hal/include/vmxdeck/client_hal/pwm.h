/**
 * @file pwm.h
 * @brief Portable PWM output channel HAL interface and opaque factory
 *        declaration.
 *
 * @addtogroup vmxdeck_client_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_hal/gpio.h>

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
 * @brief Opaque byte storage size for one concrete platform PWM channel
 *        instance.
 */
#define VMXDECK_HAL_PWM_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/** @brief Operations table for a single hardware PWM output channel. */
typedef struct vmxDeckHalPwmOps
{
    /** Starts PWM waveform generation. */
    bool (*start)(void *pCtx);
    /** Updates raw compare/duty register value. */
    void (*setCompare)(void *pCtx, uint32_t cmp);
} vmxDeckHalPwmOps_t;

/** @brief Bound PWM channel interface (vtable + backend context pointer). */
typedef struct vmxDeckHalPwm
{
    /** Operations vtable. */
    const vmxDeckHalPwmOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vmxDeckHalPwm_t;

/**
 * @brief Caller-owned concrete PWM HAL object
 *        (portable interface + opaque storage).
 */
typedef struct vmxDeckHalPwmObj
{
    /** Bound polymorphic interface. */
    vmxDeckHalPwm_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VMXDECK_HAL_PWM_STORAGE_SIZE];
} vmxDeckHalPwmObj_t;

/** @brief Portable PWM output channel identifiers. */
typedef enum vmxDeckPwmChannel
{
    VMXDECK_PWM_CH_1 = 0U,
    VMXDECK_PWM_CH_2,
    VMXDECK_PWM_CH_3,
    VMXDECK_PWM_CH_4,
} vmxDeckPwmChannel_t;

/** @brief Platform-neutral configuration for a timer PWM output channel. */
typedef struct vmxDeckHalPwmConfig
{
    /** Hardware timer instance number (e.g. `2` for TIM2). */
    uint8_t             timerId;
    vmxDeckPwmChannel_t channel;
    uint32_t            prescaler;
    uint32_t            period;
    vmxDeckGpioAfPin_t  pin;
} vmxDeckHalPwmConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VMXDECK_HAL_BACKEND`.
 */
bool vmxDeckHalPwmCreate(
    vmxDeckHalPwmObj_t          *pObj,
    const vmxDeckHalPwmConfig_t *pCfg
);

/** @brief Starts PWM generation on a bound channel. */
static inline bool
vmxDeckHalPwmStart(
    const vmxDeckHalPwm_t *pPwm
)
{
    if (pPwm != NULL && pPwm->pOps != NULL && pPwm->pOps->start != NULL)
    {
        return pPwm->pOps->start(pPwm->pCtx);
    }
    return false;
}

/** @brief Sets the raw compare value on a bound PWM channel. */
static inline void
vmxDeckHalPwmSetCompare(
    const vmxDeckHalPwm_t *pPwm,
    uint32_t               compare
)
{
    if (pPwm != NULL && pPwm->pOps != NULL && pPwm->pOps->setCompare != NULL)
    {
        pPwm->pOps->setCompare(pPwm->pCtx, compare);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_hal */
