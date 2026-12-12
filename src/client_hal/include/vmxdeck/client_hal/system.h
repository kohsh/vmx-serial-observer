/**
 * @file system.h
 * @brief Platform-neutral MCU system bootstrap, clock, tick, and halt HAL
 *        interface.
 *
 * Implemented by the active `VMXDECK_HAL_BACKEND` inside `vmxdeck::client_hal`.
 *
 * @defgroup vmxdeck_client_hal Portable Client Hardware Abstraction Layer (HAL)
 * @brief Target-swappable C11 client hardware abstraction interfaces
 *        (`vmxdeck::client_hal_if`) and factory-dispatched platform
 *        implementations (`vmxdeck::client_hal`, currently STM32F4 via
 *        `VMXDECK_HAL_BACKEND=stm32f4`).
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
typedef struct vmxDeckHalClockConfig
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
} vmxDeckHalClockConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Performs base platform MCU initialization (flash prefetch, IRQ
 *        grouping, tick).
 */
bool vmxDeckHalSystemInit(void);

/** @brief Configures system oscillator, PLL, and bus clocks from @p pCfg. */
bool vmxDeckHalSystemClockInit(const vmxDeckHalClockConfig_t *pCfg);

/** @brief Returns millisecond uptime counter from the hardware tick timer. */
uint32_t vmxDeckHalSystemGetTickMs(void);

/** @brief Blocking millisecond delay using the hardware tick timer. */
void vmxDeckHalSystemDelayMs(uint32_t ms);

/**
 * @brief Disables interrupts and halts the CPU indefinitely (fatal error path).
 */
void vmxDeckHalSystemHalt(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_hal */
