/**
 * @file hal_pwm.c
 * @brief STM32F4 Timer PWM channel HAL implementation (opaque handle, zero globals).
 */
#include "hal_pwm.h"
#include "internal/stm32_map.h"

#include <stddef.h>
#include <string.h>

struct vso_hal_pwm_handle
{
    TIM_HandleTypeDef htim;
    uint32_t          channel;
};

_Static_assert(sizeof(struct vso_hal_pwm_handle) <= sizeof(vso_hal_pwm_storage_t),
               "VSO_HAL_PWM_STORAGE_SIZE is too small");
_Static_assert(_Alignof(struct vso_hal_pwm_handle) <= _Alignof(vso_hal_pwm_storage_t),
               "vso_hal_pwm_storage_t alignment is insufficient");

static bool stm32_pwm_start(void *ctx)
{
    struct vso_hal_pwm_handle *hw = (struct vso_hal_pwm_handle *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_PWM_Start(&hw->htim, hw->channel) == HAL_OK;
}

static void stm32_pwm_set_compare(void *ctx, uint32_t cmp)
{
    struct vso_hal_pwm_handle *hw = (struct vso_hal_pwm_handle *)ctx;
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

vso_hal_pwm_handle_t *vso_hal_pwm_init(
    vso_hal_pwm_storage_t      *storage,
    const vso_hal_pwm_config_t *cfg)
{
    if (storage == NULL || cfg == NULL)
    {
        return NULL;
    }

    TIM_TypeDef *tim_inst = vso_map_timer(cfg->timer);
    if (tim_inst == NULL)
    {
        return NULL;
    }

    struct vso_hal_pwm_handle *hw = (struct vso_hal_pwm_handle *)(void *)storage;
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
        return NULL;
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
        return NULL;
    }

    return hw;
}

vso_hal_pwm_t vso_hal_pwm_as_interface(vso_hal_pwm_handle_t *handle)
{
    vso_hal_pwm_t h = { .ops = &kStm32PwmOps, .ctx = handle };
    return h;
}
