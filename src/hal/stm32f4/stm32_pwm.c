/**
 * @file stm32_pwm.c
 * @brief STM32F4 Timer PWM channel HAL implementation (opaque handle, zero globals).
 */
#include <vso/hal/pwm.h>
#include "stm32_map.h"

#include <stddef.h>
#include <string.h>

typedef struct stm32_pwm
{
    TIM_HandleTypeDef htim;
    uint32_t          channel;
} stm32_pwm_t;

_Static_assert(sizeof(stm32_pwm_t) <= VSO_HAL_PWM_STORAGE_SIZE,
               "VSO_HAL_PWM_STORAGE_SIZE is too small");
_Static_assert(_Alignof(stm32_pwm_t) <= 8u,
               "stm32_pwm_t alignment exceeds storage alignment");
_Static_assert((offsetof(vso_hal_pwm_obj_t, storage) % 8u) == 0u,
               "vso_hal_pwm_obj_t.storage must be 8-byte aligned");

static bool stm32_pwm_start(void *ctx)
{
    stm32_pwm_t *hw = (stm32_pwm_t *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_PWM_Start(&hw->htim, hw->channel) == HAL_OK;
}

static void stm32_pwm_set_compare(void *ctx, uint32_t cmp)
{
    stm32_pwm_t *hw = (stm32_pwm_t *)ctx;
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

bool vso_hal_pwm_create(
    vso_hal_pwm_obj_t          *obj,
    const vso_hal_pwm_config_t *cfg)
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

    stm32_pwm_t *hw = (stm32_pwm_t *)(void *)obj->storage;
    memset(hw, 0, sizeof(*hw));
    hw->channel = vso_map_timer_channel(cfg->channel);

    vso_enable_timer_clk(cfg->timer);
    vso_init_af_pin(&cfg->pin);

    hw->htim.Instance               = tim_inst;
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

    if (HAL_TIM_PWM_ConfigChannel(&hw->htim, &oc, hw->channel) != HAL_OK)
    {
        return false;
    }

    obj->iface.ops = &kStm32PwmOps;
    obj->iface.ctx = hw;
    return true;
}
