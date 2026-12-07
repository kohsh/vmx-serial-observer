/**
 * @file stm32_pwm.c
 * @brief STM32F4 Timer PWM channel HAL implementation (opaque handle, zero globals).
 */
#include <vso/client_hal/pwm.h>

#include <stm32f4xx_hal.h>

#include <stddef.h>
#include <string.h>

static TIM_TypeDef *map_pwm_timer(uint8_t timer_id)
{
    switch (timer_id)
    {
        case 1u:  return TIM1;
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

static void enable_pwm_timer_clk(uint8_t timer_id)
{
    switch (timer_id)
    {
        case 1u:  __HAL_RCC_TIM1_CLK_ENABLE();  break;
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

static uint32_t map_pwm_channel(vso_pwm_channel_t ch)
{
    switch (ch)
    {
        case VSO_PWM_CH_1: return TIM_CHANNEL_1;
        case VSO_PWM_CH_2: return TIM_CHANNEL_2;
        case VSO_PWM_CH_3: return TIM_CHANNEL_3;
        case VSO_PWM_CH_4: return TIM_CHANNEL_4;
        default:           return TIM_CHANNEL_1;
    }
}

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

    TIM_TypeDef *tim_inst = map_pwm_timer(cfg->timer_id);
    if (tim_inst == NULL)
    {
        return false;
    }

    stm32_pwm_t *hw = (stm32_pwm_t *)(void *)obj->storage;
    memset(hw, 0, sizeof(*hw));
    hw->channel = map_pwm_channel(cfg->channel);

    enable_pwm_timer_clk(cfg->timer_id);
    if (!vso_hal_gpio_configure_af(&cfg->pin))
    {
        return false;
    }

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
