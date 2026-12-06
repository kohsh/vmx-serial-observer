/**
 * @file hal_pwm.h
 * @brief Opaque-handle STM32 PWM timer HAL interface (zero STM32 headers or defines exposed).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_types.h"

#include <vso/hal/pwm.h>

#include <stdalign.h>
#include <stdint.h>

/** @brief Opaque byte storage size for one STM32 PWM channel instance. */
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

/** @brief Initializes a PWM channel inside @p storage and returns its opaque handle (NULL on error). */
vso_hal_pwm_handle_t *vso_hal_pwm_init(
    vso_hal_pwm_storage_t      *storage,
    const vso_hal_pwm_config_t *cfg);

/** @brief Wraps an opaque PWM handle into the portable `vso_hal_pwm_t` interface. */
vso_hal_pwm_t vso_hal_pwm_as_interface(vso_hal_pwm_handle_t *handle);

/** @} */ /* end of vso_stm32_hal */
