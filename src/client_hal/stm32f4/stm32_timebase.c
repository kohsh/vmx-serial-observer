/**
 * @file stm32_timebase.c
 * @brief STM32F4 dedicated timer HAL timebase implementation (zero globals, opaque storage).
 */
#include <vso/client_hal/timebase.h>

#include <stm32f4xx_hal.h>

#include <stddef.h>

static TIM_TypeDef *map_timebase_timer(uint8_t timer_id)
{
    switch (timer_id)
    {
        case 2u:  return TIM2;
        case 3u:  return TIM3;
        case 4u:  return TIM4;
        case 5u:  return TIM5;
        case 9u:  return TIM9;
        case 10u: return TIM10;
        case 11u: return TIM11;
        default:  return NULL;
    }
}

static void enable_timebase_timer_clk(uint8_t timer_id)
{
    switch (timer_id)
    {
        case 2u:  __HAL_RCC_TIM2_CLK_ENABLE();  break;
        case 3u:  __HAL_RCC_TIM3_CLK_ENABLE();  break;
        case 4u:  __HAL_RCC_TIM4_CLK_ENABLE();  break;
        case 5u:  __HAL_RCC_TIM5_CLK_ENABLE();  break;
        case 9u:  __HAL_RCC_TIM9_CLK_ENABLE();  break;
        case 10u: __HAL_RCC_TIM10_CLK_ENABLE(); break;
        case 11u: __HAL_RCC_TIM11_CLK_ENABLE(); break;
        default: break;
    }
}

static IRQn_Type map_timebase_timer_irqn(uint8_t timer_id)
{
    switch (timer_id)
    {
        case 2u:  return TIM2_IRQn;
        case 3u:  return TIM3_IRQn;
        case 4u:  return TIM4_IRQn;
        case 5u:  return TIM5_IRQn;
        case 11u: return TIM1_TRG_COM_TIM11_IRQn;
        default:  return TIM1_TRG_COM_TIM11_IRQn;
    }
}

typedef struct stm32_timebase
{
    TIM_HandleTypeDef htim;
    IRQn_Type         irqn;
} stm32_timebase_t;

_Static_assert(sizeof(stm32_timebase_t) <= VSO_HAL_TIMEBASE_STORAGE_SIZE,
               "VSO_HAL_TIMEBASE_STORAGE_SIZE is too small");
_Static_assert(_Alignof(stm32_timebase_t) <= 8u,
               "stm32_timebase_t alignment exceeds storage alignment");

static stm32_timebase_t *from_obj(vso_hal_timebase_obj_t *obj)
{
    return (stm32_timebase_t *)(void *)obj->storage;
}

HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    vso_hal_timebase_obj_t   *obj = NULL;
    vso_hal_timebase_config_t cfg = { 0 };
    if (!vso_board_get_timebase(&obj, &cfg) || obj == NULL || cfg.tick_hz == 0u)
    {
        return HAL_ERROR;
    }

    TIM_TypeDef *tim_inst = map_timebase_timer(cfg.timer_id);
    if (tim_inst == NULL)
    {
        return HAL_ERROR;
    }

    stm32_timebase_t  *tb        = from_obj(obj);
    RCC_ClkInitTypeDef clkConfig = { 0 };
    uint32_t           pFLatency = 0u;

    enable_timebase_timer_clk(cfg.timer_id);

    /* Compute APB2 timer clock (doubles when APB2 prescaler != 1). */
    HAL_RCC_GetClockConfig(&clkConfig, &pFLatency);
    uint32_t timClock = HAL_RCC_GetPCLK2Freq();
    if (clkConfig.APB2CLKDivider != RCC_HCLK_DIV1)
    {
        timClock *= 2u;
    }

    const uint32_t prescaler = (timClock / 1000000u) - 1u;

    tb->irqn                        = map_timebase_timer_irqn(cfg.timer_id);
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
    vso_hal_timebase_obj_t   *obj = NULL;
    vso_hal_timebase_config_t cfg = { 0 };
    if (vso_board_get_timebase(&obj, &cfg) && obj != NULL)
    {
        stm32_timebase_t *tb = from_obj(obj);
        if (tb->htim.Instance != NULL)
        {
            __HAL_TIM_DISABLE_IT(&tb->htim, TIM_IT_UPDATE);
        }
    }
}

void HAL_ResumeTick(void)
{
    vso_hal_timebase_obj_t   *obj = NULL;
    vso_hal_timebase_config_t cfg = { 0 };
    if (vso_board_get_timebase(&obj, &cfg) && obj != NULL)
    {
        stm32_timebase_t *tb = from_obj(obj);
        if (tb->htim.Instance != NULL)
        {
            __HAL_TIM_ENABLE_IT(&tb->htim, TIM_IT_UPDATE);
        }
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    vso_hal_timebase_obj_t   *obj = NULL;
    vso_hal_timebase_config_t cfg = { 0 };
    if (vso_board_get_timebase(&obj, &cfg) && obj != NULL)
    {
        stm32_timebase_t *tb = from_obj(obj);
        if (htim == &tb->htim)
        {
            HAL_IncTick();
        }
    }
}

void vso_hal_timebase_irq_handler(vso_hal_timebase_obj_t *obj)
{
    if (obj == NULL)
    {
        return;
    }
    stm32_timebase_t *tb = from_obj(obj);
    if (tb->htim.Instance != NULL)
    {
        HAL_TIM_IRQHandler(&tb->htim);
    }
}
