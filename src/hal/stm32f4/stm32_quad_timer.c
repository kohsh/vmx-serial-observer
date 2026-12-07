/**
 * @file stm32_quad_timer.c
 * @brief STM32F4 hardware quadrature timer HAL implementation (opaque handle, zero globals).
 */
#include <vso/hal/quad_timer.h>
#include "stm32_map.h"

#include <stddef.h>
#include <string.h>

typedef struct stm32_quad_timer
{
    TIM_HandleTypeDef htim;
} stm32_quad_timer_t;

_Static_assert(sizeof(stm32_quad_timer_t) <= VSO_HAL_QUAD_TIMER_STORAGE_SIZE,
               "VSO_HAL_QUAD_TIMER_STORAGE_SIZE is too small");
_Static_assert(_Alignof(stm32_quad_timer_t) <= 8u,
               "stm32_quad_timer_t alignment exceeds storage alignment");
_Static_assert((offsetof(vso_hal_quad_timer_obj_t, storage) % 8u) == 0u,
               "vso_hal_quad_timer_obj_t.storage must be 8-byte aligned");

static bool stm32_quad_start(void *ctx)
{
    stm32_quad_timer_t *hw = (stm32_quad_timer_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_Encoder_Start(&hw->htim, TIM_CHANNEL_ALL) == HAL_OK;
}

static uint16_t stm32_quad_get_count(void *ctx)
{
    stm32_quad_timer_t *hw = (stm32_quad_timer_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return 0u;
    }
    return (uint16_t)__HAL_TIM_GET_COUNTER(&hw->htim);
}

static void stm32_quad_set_count(void *ctx, uint16_t count)
{
    stm32_quad_timer_t *hw = (stm32_quad_timer_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return;
    }
    __HAL_TIM_SET_COUNTER(&hw->htim, count);
}

static const vso_hal_quad_timer_ops_t kStm32QuadTimerOps = {
    .start     = stm32_quad_start,
    .get_count = stm32_quad_get_count,
    .set_count = stm32_quad_set_count
};

bool vso_hal_quad_timer_create(
    vso_hal_quad_timer_obj_t          *obj,
    const vso_hal_quad_timer_config_t *cfg)
{
    if (obj == NULL || cfg == NULL)
    {
        return false;
    }

    TIM_TypeDef *tim_inst = vso_map_timer(cfg->timer);
    if (tim_inst == NULL)
    {
        return false;
    }

    stm32_quad_timer_t *hw = (stm32_quad_timer_t *)(void *)obj->storage;
    memset(hw, 0, sizeof(*hw));

    vso_enable_timer_clk(cfg->timer);
    vso_init_af_pin(&cfg->pin_a);
    vso_init_af_pin(&cfg->pin_b);

    hw->htim.Instance               = tim_inst;
    hw->htim.Init.Prescaler         = 0u;
    hw->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    hw->htim.Init.Period            = 0xFFFFu;
    hw->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    hw->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    TIM_Encoder_InitTypeDef enc = { 0 };
    enc.EncoderMode  = TIM_ENCODERMODE_TI12;
    enc.IC1Polarity  = TIM_ICPOLARITY_RISING;
    enc.IC1Selection = TIM_ICSELECTION_DIRECTTI;
    enc.IC1Prescaler = TIM_ICPSC_DIV1;
    enc.IC1Filter    = cfg->ic_filter;
    enc.IC2Polarity  = TIM_ICPOLARITY_RISING;
    enc.IC2Selection = TIM_ICSELECTION_DIRECTTI;
    enc.IC2Prescaler = TIM_ICPSC_DIV1;
    enc.IC2Filter    = cfg->ic_filter;

    if (HAL_TIM_Encoder_Init(&hw->htim, &enc) != HAL_OK)
    {
        return false;
    }

    obj->iface.ops = &kStm32QuadTimerOps;
    obj->iface.ctx = hw;
    return true;
}
