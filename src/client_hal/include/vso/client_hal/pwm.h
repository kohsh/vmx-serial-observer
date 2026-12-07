/**
 * @file pwm.h
 * @brief Portable PWM output channel HAL interface and opaque factory
 *        declaration.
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
 * @brief Opaque byte storage size for one concrete platform PWM channel
 *        instance.
 */
#define VSO_HAL_PWM_STORAGE_SIZE (96U)

/* ==== Types =============================================================== */

/** @brief Operations table for a single hardware PWM output channel. */
typedef struct vsoHalPwmOps
{
    /** Starts PWM waveform generation. */
    bool (*start)(void *pCtx);
    /** Updates raw compare/duty register value. */
    void (*setCompare)(void *pCtx, uint32_t cmp);
} vsoHalPwmOps_t;

/** @brief Bound PWM channel interface (vtable + backend context pointer). */
typedef struct vsoHalPwm
{
    /** Operations vtable. */
    const vsoHalPwmOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vsoHalPwm_t;

/**
 * @brief Caller-owned concrete PWM HAL object
 *        (portable interface + opaque storage).
 */
typedef struct vsoHalPwmObj
{
    /** Bound polymorphic interface. */
    vsoHalPwm_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VSO_HAL_PWM_STORAGE_SIZE];
} vsoHalPwmObj_t;

/** @brief Portable PWM output channel identifiers. */
typedef enum vsoPwmChannel
{
    VSO_PWM_CH_1 = 0U,
    VSO_PWM_CH_2,
    VSO_PWM_CH_3,
    VSO_PWM_CH_4,
} vsoPwmChannel_t;

/** @brief Platform-neutral configuration for a timer PWM output channel. */
typedef struct vsoHalPwmConfig
{
    /** Hardware timer instance number (e.g. `2` for TIM2). */
    uint8_t         timerId;
    vsoPwmChannel_t channel;
    uint32_t        prescaler;
    uint32_t        period;
    vsoGpioAfPin_t  pin;
} vsoHalPwmConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VSO_HAL_BACKEND`.
 */
bool vsoHalPwmCreate(vsoHalPwmObj_t *pObj, const vsoHalPwmConfig_t *pCfg);

/** @brief Starts PWM generation on a bound channel. */
static inline bool vsoHalPwmStart(const vsoHalPwm_t *pPwm)
{
    if (pPwm != NULL && pPwm->pOps != NULL && pPwm->pOps->start != NULL)
    {
        return pPwm->pOps->start(pPwm->pCtx);
    }
    return false;
}

/** @brief Sets the raw compare value on a bound PWM channel. */
static inline void vsoHalPwmSetCompare(const vsoHalPwm_t *pPwm,
                                       uint32_t           compare)
{
    if (pPwm != NULL && pPwm->pOps != NULL && pPwm->pOps->setCompare != NULL)
    {
        pPwm->pOps->setCompare(pPwm->pCtx, compare);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_hal */
