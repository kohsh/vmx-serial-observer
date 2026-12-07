/**
 * @file pwm.h
 * @brief Portable PWM output channel HAL interface and opaque factory declaration.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>

#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Opaque byte storage size for one concrete platform PWM channel instance. */
#define VSO_HAL_PWM_STORAGE_SIZE  (96u)

/** @brief Operations table for a single hardware PWM output channel. */
typedef struct vso_hal_pwm_ops
{
    bool (*start)(void *ctx);                     /**< Starts PWM waveform generation. */
    void (*set_compare)(void *ctx, uint32_t cmp); /**< Updates raw compare/duty register value. */
} vso_hal_pwm_ops_t;

/** @brief Bound PWM channel interface (vtable + backend context pointer). */
typedef struct vso_hal_pwm
{
    const vso_hal_pwm_ops_t *ops; /**< Operations vtable. */
    void                    *ctx; /**< Concrete HAL instance pointer. */
} vso_hal_pwm_t;

/** @brief Caller-owned concrete PWM HAL object (portable interface + opaque storage). */
typedef struct vso_hal_pwm_obj
{
    vso_hal_pwm_t      iface;                             /**< Bound polymorphic interface. */
    alignas(8) uint8_t storage[VSO_HAL_PWM_STORAGE_SIZE]; /**< Backend-private state. */
} vso_hal_pwm_obj_t;

/** @brief Portable PWM output channel identifiers. */
typedef enum vso_pwm_channel
{
    VSO_PWM_CH_1 = 0u,
    VSO_PWM_CH_2,
    VSO_PWM_CH_3,
    VSO_PWM_CH_4
} vso_pwm_channel_t;

/** @brief Platform-neutral configuration for a timer PWM output channel. */
typedef struct vso_hal_pwm_config
{
    uint8_t           timer_id;  /**< Hardware timer instance number (e.g. `2` for TIM2). */
    vso_pwm_channel_t channel;
    uint32_t          prescaler;
    uint32_t          period;
    vso_gpio_af_pin_t pin;
} vso_hal_pwm_config_t;

/** @brief Factory initializing @p obj in-place via the active `VSO_HAL_BACKEND`. */
bool vso_hal_pwm_create(
    vso_hal_pwm_obj_t          *obj,
    const vso_hal_pwm_config_t *cfg);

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

/** @} */ /* end of vso_client_hal */
