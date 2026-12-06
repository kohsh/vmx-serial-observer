/**
 * @file hal_pwm.h
 * @brief STM32F4 Timer PWM channel HAL adapter implementing `vso_hal_pwm_t` (zero globals).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_rcc_util.h"

#include <vso/hal/pwm.h>

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Configuration for an STM32 timer PWM output channel. */
typedef struct vso_stm32_pwm_config
{
    TIM_TypeDef       *instance;  /**< Timer peripheral base (e.g. TIM2). */
    uint32_t           channel;   /**< Timer channel (e.g. TIM_CHANNEL_2). */
    uint32_t           prescaler; /**< Timer prescaler register value. */
    uint32_t           period;    /**< Timer auto-reload period (ARR). */
    vso_stm32_af_pin_t pin;       /**< Output AF GPIO pin descriptor. */
} vso_stm32_pwm_config_t;

/** @brief Concrete STM32 PWM channel instance (lives inside the global object tree). */
typedef struct vso_stm32_pwm
{
    TIM_HandleTypeDef htim;
    uint32_t          channel;
} vso_stm32_pwm_t;

/** @brief Enables clocks, configures AF pin and TIM PWM channel on @p hw. */
bool vso_stm32_pwm_init(vso_stm32_pwm_t *hw, const vso_stm32_pwm_config_t *cfg);

/** @brief Returns a portable `vso_hal_pwm_t` interface bound to @p hw. */
vso_hal_pwm_t vso_stm32_pwm_as_hal(vso_stm32_pwm_t *hw);

/** @} */ /* end of vso_stm32_hal */
