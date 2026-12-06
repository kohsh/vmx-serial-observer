/**
 * @file hal_timebase.c
 * @brief STM32F4 dedicated timer HAL timebase implementation (zero globals, opaque storage).
 */
#include "hal_timebase.h"
#include "internal/stm32_map.h"

#include <stddef.h>

struct vso_hal_timebase_handle
{
    TIM_HandleTypeDef htim;
    IRQn_Type         irqn;
};

_Static_assert(sizeof(struct vso_hal_timebase_handle) <= sizeof(vso_hal_timebase_storage_t),
               "VSO_HAL_TIMEBASE_STORAGE_SIZE is too small");
_Static_assert(_Alignof(struct vso_hal_timebase_handle) <= _Alignof(vso_hal_timebase_storage_t),
               "vso_hal_timebase_storage_t alignment is insufficient");

static struct vso_hal_timebase_handle *from_storage(vso_hal_timebase_storage_t *storage)
{
    return (struct vso_hal_timebase_handle *)(void *)storage;
}

HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    vso_hal_timebase_storage_t *storage = NULL;
    vso_hal_timebase_config_t   cfg     = { 0 };
    if (!vso_board_get_timebase(&storage, &cfg) || storage == NULL || cfg.tick_hz == 0u)
    {
        return HAL_ERROR;
    }

    TIM_TypeDef *tim_inst = vso_map_timer(cfg.timer);
    if (tim_inst == NULL)
    {
        return HAL_ERROR;
    }

    struct vso_hal_timebase_handle *tb = from_storage(storage);
    RCC_ClkInitTypeDef clkConfig = { 0 };
    uint32_t           pFLatency = 0u;

    vso_enable_timer_clk(cfg.timer);

    /* Compute APB2 timer clock (doubles when APB2 prescaler != 1). */
    HAL_RCC_GetClockConfig(&clkConfig, &pFLatency);
    uint32_t timClock = HAL_RCC_GetPCLK2Freq();
    if (clkConfig.APB2CLKDivider != RCC_HCLK_DIV1)
    {
        timClock *= 2u;
    }

    const uint32_t prescaler = (timClock / 1000000u) - 1u;

    tb->irqn                        = vso_map_timer_irqn(cfg.timer);
    tb->htim.Instance               = tim_inst;
    tb->htim.Init.Period            = (1000000u / cfg.tick_hz) - 1u;
    tb->htim.Init.Prescaler         = prescaler;
    tb->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    tb->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    tb->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    if (HAL_TIM_Base_Init(&tb->htim) != HAL_OK)
    {
        return HAL_ERROR;
    }

    __HAL_TIM_CLEAR_FLAG(&tb->htim, TIM_FLAG_UPDATE);

    if (HAL_TIM_Base_Start_IT(&tb->htim) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (TickPriority < (1UL << __NVIC_PRIO_BITS))
    {
        HAL_NVIC_SetPriority(tb->irqn, TickPriority, 0u);
        HAL_NVIC_EnableIRQ(tb->irqn);
        uwTickPrio = TickPriority;
        return HAL_OK;
    }

    return HAL_ERROR;
}

void HAL_SuspendTick(void)
{
    vso_hal_timebase_storage_t *storage = NULL;
    vso_hal_timebase_config_t   cfg     = { 0 };
    if (vso_board_get_timebase(&storage, &cfg) && storage != NULL)
    {
        struct vso_hal_timebase_handle *tb = from_storage(storage);
        if (tb->htim.Instance != NULL)
        {
            __HAL_TIM_DISABLE_IT(&tb->htim, TIM_IT_UPDATE);
        }
    }
}

void HAL_ResumeTick(void)
{
    vso_hal_timebase_storage_t *storage = NULL;
    vso_hal_timebase_config_t   cfg     = { 0 };
    if (vso_board_get_timebase(&storage, &cfg) && storage != NULL)
    {
        struct vso_hal_timebase_handle *tb = from_storage(storage);
        if (tb->htim.Instance != NULL)
        {
            __HAL_TIM_ENABLE_IT(&tb->htim, TIM_IT_UPDATE);
        }
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    vso_hal_timebase_storage_t *storage = NULL;
    vso_hal_timebase_config_t   cfg     = { 0 };
    if (vso_board_get_timebase(&storage, &cfg) && storage != NULL)
    {
        struct vso_hal_timebase_handle *tb = from_storage(storage);
        if (htim == &tb->htim)
        {
            HAL_IncTick();
        }
    }
}

void vso_hal_timebase_irq_handler(vso_hal_timebase_storage_t *storage)
{
    if (storage == NULL)
    {
        return;
    }
    struct vso_hal_timebase_handle *tb = from_storage(storage);
    if (tb->htim.Instance != NULL)
    {
        HAL_TIM_IRQHandler(&tb->htim);
    }
}
