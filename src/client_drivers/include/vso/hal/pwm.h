/**
 * @file pwm.h
 * @brief Portable PWM output channel abstraction interface passed by reference to drivers.
 *
 * @addtogroup vso_hal_if
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Operations table for a single hardware PWM output channel. */
typedef struct vso_hal_pwm_ops
{
    bool (*start)(void *ctx);                     /**< Starts PWM waveform generation. */
    void (*set_compare)(void *ctx, uint32_t cmp); /**< Updates raw compare/duty register value. */
} vso_hal_pwm_ops_t;

/** @brief Bound PWM channel handle (vtable + concrete HAL instance pointer). */
typedef struct vso_hal_pwm
{
    const vso_hal_pwm_ops_t *ops; /**< Operations vtable. */
    void                    *ctx; /**< Concrete HAL PWM object passed by pointer. */
} vso_hal_pwm_t;

/** @brief Starts PWM generation on a bound channel. */
static inline bool vso_hal_pwm_start(const vso_hal_pwm_t *pwm)
{
    if (pwm != NULL && pwm->ops != NULL && pwm->ops->start != NULL)
    {
        return pwm->ops->start(pwm->ctx);
    }
    return false;
}

/** @brief Sets the raw compare value on a bound PWM channel. */
static inline void vso_hal_pwm_set_compare(const vso_hal_pwm_t *pwm, uint32_t compare)
{
    if (pwm != NULL && pwm->ops != NULL && pwm->ops->set_compare != NULL)
    {
        pwm->ops->set_compare(pwm->ctx, compare);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal_if */
