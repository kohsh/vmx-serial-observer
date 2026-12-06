/**
 * @file pwm.h
 * @brief Portable PWM output channel HAL interface and opaque factory declaration.
 *
 * @addtogroup vso_hal
 * @{
 */
#pragma once

#include <vso/hal/types.h>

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

/** @brief Opaque handle representing an initialized hardware PWM channel. */
typedef struct vso_hal_pwm_handle vso_hal_pwm_handle_t;

/** @brief Caller-owned aligned storage for one opaque PWM instance. */
typedef struct vso_hal_pwm_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_PWM_STORAGE_SIZE];
} vso_hal_pwm_storage_t;

/** @brief Platform-neutral configuration for a timer PWM output channel. */
typedef struct vso_hal_pwm_config
{
    vso_timer_id_t      timer;
    vso_timer_channel_t channel;
    uint32_t            prescaler;
    uint32_t            period;
    vso_gpio_af_pin_t   pin;
} vso_hal_pwm_config_t;

/** @brief Operations table for a single hardware PWM output channel. */
typedef struct vso_hal_pwm_ops
{
    bool (*start)(void *ctx);                     /**< Starts PWM waveform generation. */
    void (*set_compare)(void *ctx, uint32_t cmp); /**< Updates raw compare/duty register value. */
} vso_hal_pwm_ops_t;

/** @brief Bound PWM channel interface handle (vtable + backend instance pointer). */
typedef struct vso_hal_pwm
{
    const vso_hal_pwm_ops_t *ops; /**< Operations vtable. */
    void                    *ctx; /**< Concrete HAL PWM handle passed by pointer. */
} vso_hal_pwm_t;

/** @brief Factory initializing a PWM channel inside @p storage via the active `VSO_HAL_BACKEND`. */
vso_hal_pwm_handle_t *vso_hal_pwm_create(
    vso_hal_pwm_storage_t      *storage,
    const vso_hal_pwm_config_t *cfg);

/** @brief Wraps an opaque PWM handle into the portable `vso_hal_pwm_t` interface. */
vso_hal_pwm_t vso_hal_pwm_as_interface(vso_hal_pwm_handle_t *handle);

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

/** @} */ /* end of vso_hal */
