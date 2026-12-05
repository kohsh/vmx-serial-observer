/**
 * @file stm32f4xx_hal_timebase_tim.c
 * @ingroup vso_client_firmware
 * @brief Dedicated TIM11 1 kHz timebase for STM32 HAL so FreeRTOS owns SysTick.
 *
 * Overrides weak HAL timebase functions (`HAL_InitTick`, `HAL_SuspendTick`,
 * `HAL_ResumeTick`) using TIM11 (APB2 @ 96 MHz) so HAL timeouts work cleanly
 * alongside the FreeRTOS scheduler without conflicting with `SysTick_Handler`.
 */

/* ==== Includes =========================================================== */
#include "stm32f4xx_hal.h"

/* ==== Globals ============================================================ */
TIM_HandleTypeDef htim11 = { 0 };

/* ==== Functions ========================================================== */

/**
 * @brief Configures TIM11 to generate a 1 kHz (1 ms) HAL tick interrupt.
 * @param TickPriority NVIC preemption priority for `TIM1_TRG_COM_TIM11_IRQn`.
 * @return `HAL_OK` on success, `HAL_ERROR` otherwise.
 */
HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    RCC_ClkInitTypeDef clkConfig = { 0 };
    uint32_t           pFLatency = 0u;

    __HAL_RCC_TIM11_CLK_ENABLE();

    /* Compute TIM11 input clock (APB2 timer clock doubles when APB2 prescaler != 1). */
    HAL_RCC_GetClockConfig(&clkConfig, &pFLatency);
    uint32_t timClock = HAL_RCC_GetPCLK2Freq();
    if (clkConfig.APB2CLKDivider != RCC_HCLK_DIV1)
    {
        timClock *= 2u;
    }

    /* Prescale to 1 MHz counter clock, auto-reload every 1000 counts -> 1 kHz tick. */
    const uint32_t prescaler = (timClock / 1000000u) - 1u;

    htim11.Instance               = TIM11;
    htim11.Init.Period            = (1000000u / 1000u) - 1u;
    htim11.Init.Prescaler         = prescaler;
    htim11.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim11.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim11.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    if (HAL_TIM_Base_Init(&htim11) != HAL_OK)
    {
        return HAL_ERROR;
    }

    __HAL_TIM_CLEAR_FLAG(&htim11, TIM_FLAG_UPDATE);

    if (HAL_TIM_Base_Start_IT(&htim11) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (TickPriority < (1UL << __NVIC_PRIO_BITS))
    {
        HAL_NVIC_SetPriority(TIM1_TRG_COM_TIM11_IRQn, TickPriority, 0u);
        HAL_NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);
        uwTickPrio = TickPriority;
        return HAL_OK;
    }

    return HAL_ERROR;
}

void HAL_SuspendTick(void)
{
    __HAL_TIM_DISABLE_IT(&htim11, TIM_IT_UPDATE);
}

void HAL_ResumeTick(void)
{
    __HAL_TIM_ENABLE_IT(&htim11, TIM_IT_UPDATE);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM11)
    {
        HAL_IncTick();
    }
}
