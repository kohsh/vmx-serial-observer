/**
 * @file hal_clock.h
 * @brief STM32F411CE PLL & bus clock configuration HAL (parameterized, zero globals).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Parameterized HSE + PLL + bus clock configuration. */
typedef struct vso_stm32_clock_config
{
    uint32_t pll_m;
    uint32_t pll_n;
    uint32_t pll_p;
    uint32_t pll_q;
    uint32_t ahb_divider;
    uint32_t apb1_divider;
    uint32_t apb2_divider;
    uint32_t flash_latency;
    uint32_t voltage_scaling;
} vso_stm32_clock_config_t;

/** @brief Configures system clocks according to @p cfg. Returns false on HAL error. */
bool vso_stm32_clock_init(const vso_stm32_clock_config_t *cfg);

/** @} */ /* end of vso_stm32_hal */
