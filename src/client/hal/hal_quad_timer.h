/**
 * @file hal_quad_timer.h
 * @brief STM32F4 hardware quadrature encoder timer HAL implementing `vso_hal_quad_timer_t`.
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_rcc_util.h"

#include <vso/hal/quad_timer.h>

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Configuration for an STM32 hardware quadrature encoder timer. */
typedef struct vso_stm32_quad_timer_config
{
    TIM_TypeDef       *instance;  /**< Timer peripheral base (e.g. TIM3, TIM4). */
    uint32_t           ic_filter; /**< Input capture glitch filter [0x0..0xF]. */
    vso_stm32_af_pin_t pin_a;     /**< Channel A AF GPIO pin descriptor. */
    vso_stm32_af_pin_t pin_b;     /**< Channel B AF GPIO pin descriptor. */
} vso_stm32_quad_timer_config_t;

/** @brief Concrete STM32 quadrature timer instance (lives inside the global object tree). */
typedef struct vso_stm32_quad_timer
{
    TIM_HandleTypeDef htim;
} vso_stm32_quad_timer_t;

/** @brief Enables clocks, configures CH1/CH2 AF pins, and initializes encoder timer @p hw. */
bool vso_stm32_quad_timer_init(
    vso_stm32_quad_timer_t              *hw,
    const vso_stm32_quad_timer_config_t *cfg);

/** @brief Returns a portable `vso_hal_quad_timer_t` interface bound to @p hw. */
vso_hal_quad_timer_t vso_stm32_quad_timer_as_hal(vso_stm32_quad_timer_t *hw);

/** @} */ /* end of vso_stm32_hal */
