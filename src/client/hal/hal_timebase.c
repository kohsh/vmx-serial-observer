/**
 * @file hal_timebase.c
 * @brief Dedicated STM32 timer HAL timebase implementation (zero globals).
 */
#include "hal_timebase.h"
#include "hal_rcc_util.h"

HAL_StatusTypeDef vso_stm32_timebase_init(
    vso_stm32_timebase_t              *tb,
    const vso_stm32_timebase_config_t *cfg,
    uint32_t                           tick_priority)
{
    if (tb == NULL || cfg == NULL || cfg->instance == NULL || cfg->tick_hz == 0u)
    {
        return HAL_ERROR;
    }

    RCC_ClkInitTypeDef clkConfig = { 0 };
    uint32_t           pFLatency = 0u;

    vso_stm32_enable_tim_clk(cfg->instance);

    /* Compute APB2 timer clock (doubles when APB2 prescaler != 1). */
    HAL_RCC_GetClockConfig(&clkConfig, &pFLatency);
    uint32_t timClock = HAL_RCC_GetPCLK2Freq();
    if (clkConfig.APB2CLKDivider != RCC_HCLK_DIV1)
    {
        timClock *= 2u;
    }

    /* Prescale to 1 MHz counter clock, auto-reload for cfg->tick_hz. */
    const uint32_t prescaler = (timClock / 1000000u) - 1u;

    tb->irqn                          = cfg->irqn;
    tb->htim.Instance                 = cfg->instance;
    tb->htim.Init.Period              = (1000000u / cfg->tick_hz) - 1u;
    tb->htim.Init.Prescaler           = prescaler;
    tb->htim.Init.ClockDivision       = TIM_CLOCKDIVISION_DIV1;
    tb->htim.Init.CounterMode         = TIM_COUNTERMODE_UP;
    tb->htim.Init.AutoReloadPreload   = TIM_AUTORELOAD_PRELOAD_DISABLE;

    if (HAL_TIM_Base_Init(&tb->htim) != HAL_OK)
    {
        return HAL_ERROR;
    }

    __HAL_TIM_CLEAR_FLAG(&tb->htim, TIM_FLAG_UPDATE);

    if (HAL_TIM_Base_Start_IT(&tb->htim) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (tick_priority < (1UL << __NVIC_PRIO_BITS))
    {
        HAL_NVIC_SetPriority(cfg->irqn, tick_priority, 0u);
        HAL_NVIC_EnableIRQ(cfg->irqn);
        uwTickPrio = tick_priority;
        return HAL_OK;
    }

    return HAL_ERROR;
}

void vso_stm32_timebase_suspend(vso_stm32_timebase_t *tb)
{
    if (tb != NULL && tb->htim.Instance != NULL)
    {
        __HAL_TIM_DISABLE_IT(&tb->htim, TIM_IT_UPDATE);
    }
}

void vso_stm32_timebase_resume(vso_stm32_timebase_t *tb)
{
    if (tb != NULL && tb->htim.Instance != NULL)
    {
        __HAL_TIM_ENABLE_IT(&tb->htim, TIM_IT_UPDATE);
    }
}

void vso_stm32_timebase_irq_handler(vso_stm32_timebase_t *tb)
{
    if (tb != NULL && tb->htim.Instance != NULL)
    {
        HAL_TIM_IRQHandler(&tb->htim);
    }
}
