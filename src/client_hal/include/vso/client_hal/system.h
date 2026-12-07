/**
 * @file system.h
 * @brief Platform-neutral MCU system bootstrap, clock, tick, and halt HAL
 *        interface.
 *
 * Implemented by the active `VSO_HAL_BACKEND` inside `vso::client_hal`.
 *
 * @defgroup vso_client_hal Portable Client Hardware Abstraction Layer (HAL)
 * @brief Target-swappable C11 client hardware abstraction interfaces
 *        (`vso::client_hal_if`) and factory-dispatched platform
 *        implementations (`vso::client_hal`, currently STM32F4 via
 *        `VSO_HAL_BACKEND=stm32f4`).
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Parameterized PLL and bus clock configuration using pure numeric
 *        dividers.
 */
typedef struct vsoHalClockConfig
{
    /** Oscillator input divider M. */
    uint32_t pllM;
    /** PLL VCO multiplier N. */
    uint32_t pllN;
    /** Main SYSCLK divider P (2, 4, 6, or 8). */
    uint32_t pllP;
    /** USB 48 MHz divider Q. */
    uint32_t pllQ;
    /** AHB prescaler (1, 2, 4, ...). */
    uint32_t ahbDiv;
    /** APB1 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb1Div;
    /** APB2 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb2Div;
    /** Flash read latency wait states. */
    uint32_t flashWaitStates;
    /** Core regulator scale (1, 2, or 3). */
    uint32_t voltageScale;
} vsoHalClockConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Performs base platform MCU initialization (flash prefetch, IRQ
 *        grouping, tick).
 */
bool vsoHalSystemInit(void);

/** @brief Configures system oscillator, PLL, and bus clocks from @p pCfg. */
bool vsoHalSystemClockInit(const vsoHalClockConfig_t *pCfg);

/** @brief Returns millisecond uptime counter from the hardware tick timer. */
uint32_t vsoHalSystemGetTickMs(void);

/** @brief Blocking millisecond delay using the hardware tick timer. */
void vsoHalSystemDelayMs(uint32_t ms);

/**
 * @brief Disables interrupts and halts the CPU indefinitely (fatal error path).
 */
void vsoHalSystemHalt(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_hal */
