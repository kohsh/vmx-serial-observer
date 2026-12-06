/**
 * @file hal_system.h
 * @brief Platform-neutral MCU system bootstrap, clock, tick, and halt HAL interface.
 *
 * Exposes zero STM32 headers, macros, or register types.
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/** @brief Parameterized PLL and bus clock configuration using pure numeric dividers. */
typedef struct vso_hal_clock_config
{
    uint32_t pll_m;             /**< HSE input divider M (e.g. 25 for 25 MHz HSE -> 1 MHz). */
    uint32_t pll_n;             /**< PLL VCO multiplier N (e.g. 192 -> 192 MHz VCO). */
    uint32_t pll_p;             /**< Main SYSCLK divider P (2, 4, 6, or 8). */
    uint32_t pll_q;             /**< USB 48 MHz divider Q (2..15, e.g. 4). */
    uint32_t ahb_div;           /**< AHB prescaler (1, 2, 4, ...). */
    uint32_t apb1_div;          /**< APB1 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb2_div;          /**< APB2 prescaler (1, 2, 4, 8, 16). */
    uint32_t flash_wait_states; /**< Flash read latency wait states (0..7). */
    uint32_t voltage_scale;     /**< Core regulator scale (1, 2, or 3). */
} vso_hal_clock_config_t;

/** @brief Performs base MCU hardware initialization (flash prefetch, NVIC grouping, tick). */
bool vso_hal_system_init(void);

/** @brief Configures system oscillator, PLL, and bus clocks from @p cfg. */
bool vso_hal_system_clock_init(const vso_hal_clock_config_t *cfg);

/** @brief Returns millisecond uptime counter from the hardware tick timer. */
uint32_t vso_hal_system_get_tick_ms(void);

/** @brief Blocking millisecond busy-wait delay using the hardware tick timer. */
void vso_hal_system_delay_ms(uint32_t ms);

/** @brief Disables interrupts and halts the CPU indefinitely (fatal error path). */
void vso_hal_system_halt(void);

/** @} */ /* end of vso_stm32_hal */
