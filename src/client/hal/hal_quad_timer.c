/**
 * @file hal_quad_timer.c
 * @brief STM32F4 hardware quadrature timer HAL implementation (zero globals).
 */
#include "hal_quad_timer.h"

#include <string.h>

static bool stm32_quad_start(void *ctx)
{
    vso_stm32_quad_timer_t *hw = (vso_stm32_quad_timer_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_Encoder_Start(&hw->htim, TIM_CHANNEL_ALL) == HAL_OK;
}

static uint16_t stm32_quad_get_count(void *ctx)
{
    vso_stm32_quad_timer_t *hw = (vso_stm32_quad_timer_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return 0u;
    }
    return (uint16_t)__HAL_TIM_GET_COUNTER(&hw->htim);
}

static void stm32_quad_set_count(void *ctx, uint16_t count)
{
    vso_stm32_quad_timer_t *hw = (vso_stm32_quad_timer_t *)ctx;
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

bool vso_stm32_quad_timer_init(
    vso_stm32_quad_timer_t              *hw,
    const vso_stm32_quad_timer_config_t *cfg)
{
    if (hw == NULL || cfg == NULL || cfg->instance == NULL)
    {
        return false;
    }

    memset(hw, 0, sizeof(*hw));

    vso_stm32_enable_tim_clk(cfg->instance);
    vso_stm32_init_af_pin(&cfg->pin_a);
    vso_stm32_init_af_pin(&cfg->pin_b);

    hw->htim.Instance               = cfg->instance;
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

    return HAL_TIM_Encoder_Init(&hw->htim, &enc) == HAL_OK;
}

vso_hal_quad_timer_t vso_stm32_quad_timer_as_hal(vso_stm32_quad_timer_t *hw)
{
    vso_hal_quad_timer_t h = { .ops = &kStm32QuadTimerOps, .ctx = hw };
    return h;
}
