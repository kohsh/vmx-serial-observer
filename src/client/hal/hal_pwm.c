/**
 * @file hal_pwm.c
 * @brief STM32F4 Timer PWM channel HAL adapter implementation (zero globals).
 */
#include "hal_pwm.h"

#include <string.h>

static bool stm32_pwm_start(void *ctx)
{
    vso_stm32_pwm_t *hw = (vso_stm32_pwm_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_PWM_Start(&hw->htim, hw->channel) == HAL_OK;
}

static void stm32_pwm_set_compare(void *ctx, uint32_t cmp)
{
    vso_stm32_pwm_t *hw = (vso_stm32_pwm_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return;
    }
    __HAL_TIM_SET_COMPARE(&hw->htim, hw->channel, cmp);
}

static const vso_hal_pwm_ops_t kStm32PwmOps = {
    .start       = stm32_pwm_start,
    .set_compare = stm32_pwm_set_compare
};

bool vso_stm32_pwm_init(vso_stm32_pwm_t *hw, const vso_stm32_pwm_config_t *cfg)
{
    if (hw == NULL || cfg == NULL || cfg->instance == NULL)
    {
        return false;
    }

    memset(hw, 0, sizeof(*hw));
    hw->channel = cfg->channel;

    vso_stm32_enable_tim_clk(cfg->instance);
    vso_stm32_init_af_pin(&cfg->pin);

    hw->htim.Instance               = cfg->instance;
    hw->htim.Init.Prescaler         = cfg->prescaler;
    hw->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    hw->htim.Init.Period            = cfg->period;
    hw->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    hw->htim.Init.RepetitionCounter = 0u;
    hw->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;

    if (HAL_TIM_PWM_Init(&hw->htim) != HAL_OK)
    {
        return false;
    }

    TIM_OC_InitTypeDef oc = { 0 };
    oc.OCMode       = TIM_OCMODE_PWM1;
    oc.Pulse        = 0u;
    oc.OCPolarity   = TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity  = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode   = TIM_OCFAST_DISABLE;
    oc.OCIdleState  = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;

    return HAL_TIM_PWM_ConfigChannel(&hw->htim, &oc, hw->channel) == HAL_OK;
}

vso_hal_pwm_t vso_stm32_pwm_as_hal(vso_stm32_pwm_t *hw)
{
    vso_hal_pwm_t h = { .ops = &kStm32PwmOps, .ctx = hw };
    return h;
}
