/**
 * @file hal_quad_timer.c
 * @brief STM32F4 hardware quadrature timer HAL implementation (opaque handle, zero globals).
 */
#include "hal_quad_timer.h"
#include "internal/stm32_map.h"

#include <stddef.h>
#include <string.h>

struct vso_hal_quad_timer_handle
{
    TIM_HandleTypeDef htim;
};

_Static_assert(sizeof(struct vso_hal_quad_timer_handle) <= sizeof(vso_hal_quad_timer_storage_t),
               "VSO_HAL_QUAD_TIMER_STORAGE_SIZE is too small");
_Static_assert(_Alignof(struct vso_hal_quad_timer_handle) <= _Alignof(vso_hal_quad_timer_storage_t),
               "vso_hal_quad_timer_storage_t alignment is insufficient");

static bool stm32_quad_start(void *ctx)
{
    struct vso_hal_quad_timer_handle *hw = (struct vso_hal_quad_timer_handle *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_Encoder_Start(&hw->htim, TIM_CHANNEL_ALL) == HAL_OK;
}

static uint16_t stm32_quad_get_count(void *ctx)
{
    struct vso_hal_quad_timer_handle *hw = (struct vso_hal_quad_timer_handle *)ctx;
    if (hw == NULL || hw->htim.Instance == NULL)
    {
        return 0u;
    }
    return (uint16_t)__HAL_TIM_GET_COUNTER(&hw->htim);
}

static void stm32_quad_set_count(void *ctx, uint16_t count)
{
    struct vso_hal_quad_timer_handle *hw = (struct vso_hal_quad_timer_handle *)ctx;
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

vso_hal_quad_timer_handle_t *vso_hal_quad_timer_init(
    vso_hal_quad_timer_storage_t      *storage,
    const vso_hal_quad_timer_config_t *cfg)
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

    struct vso_hal_quad_timer_handle *hw = (struct vso_hal_quad_timer_handle *)(void *)storage;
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
        return NULL;
    }

    return hw;
}

vso_hal_quad_timer_t vso_hal_quad_timer_as_interface(vso_hal_quad_timer_handle_t *handle)
{
    vso_hal_quad_timer_t h = { .ops = &kStm32QuadTimerOps, .ctx = handle };
    return h;
}
