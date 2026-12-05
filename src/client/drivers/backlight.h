/**
 * @file backlight.h
 * @brief TIM1_CH1 (PA8) 20 kHz PWM backlight driver for the GMT020-02 LCD.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Global TIM1 handle for LCD backlight PWM. */
extern TIM_HandleTypeDef g_vsoBacklightTim;

/** @brief Initializes TIM1_CH1 (PA8) at 20 kHz PWM and sets initial brightness. */
bool vso_backlight_init(uint8_t initial_pct);

/** @brief Sets LCD backlight brightness percentage [0..100]. */
void vso_backlight_set(uint8_t percent);

/** @} */ /* end of vso_client_drivers */
