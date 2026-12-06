/**
 * @file hal_timebase.h
 * @brief Dedicated STM32 timer 1 kHz HAL tick timebase (zero globals, passed by pointer).
 *
 * Allows FreeRTOS to own Cortex-M SysTick while STM32CubeF4 HAL timeouts use a dedicated
 * hardware timer (e.g. TIM11) stored in the application's global object tree.
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Configuration for the dedicated HAL tick timer. */
typedef struct vso_stm32_timebase_config
{
    TIM_TypeDef *instance; /**< Timer peripheral base (e.g. TIM11). */
    IRQn_Type    irqn;     /**< NVIC IRQ number (e.g. TIM1_TRG_COM_TIM11_IRQn). */
    uint32_t     tick_hz;  /**< Tick frequency in Hz (typically 1000). */
} vso_stm32_timebase_config_t;

/** @brief Concrete STM32 timebase timer instance (lives inside the global object tree). */
typedef struct vso_stm32_timebase
{
    TIM_HandleTypeDef htim;
    IRQn_Type         irqn;
} vso_stm32_timebase_t;

/** @brief Configures and starts the dedicated HAL tick timer with @p tick_priority. */
HAL_StatusTypeDef vso_stm32_timebase_init(
    vso_stm32_timebase_t              *tb,
    const vso_stm32_timebase_config_t *cfg,
    uint32_t                           tick_priority);

/** @brief Suspends HAL tick timer interrupts. */
void vso_stm32_timebase_suspend(vso_stm32_timebase_t *tb);

/** @brief Resumes HAL tick timer interrupts. */
void vso_stm32_timebase_resume(vso_stm32_timebase_t *tb);

/** @brief Handles timer update IRQ for @p tb. */
void vso_stm32_timebase_irq_handler(vso_stm32_timebase_t *tb);

/** @} */ /* end of vso_stm32_hal */
