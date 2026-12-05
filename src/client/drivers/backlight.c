/**
 * @file backlight.c
 * @brief TIM2_CH2 (PA1) 20 kHz PWM backlight dimming implementation.
 */
#include "backlight.h"
#include "board_pinout.h"

TIM_HandleTypeDef g_vsoBacklightTim = { 0 };

bool vso_backlight_init(uint8_t initial_pct)
{
    /* APB1 timer clock = 96 MHz (2x 48 MHz PCLK1) -> Prescaler = 47 -> 2 MHz -> Period = 99 -> 20 kHz PWM. */
    g_vsoBacklightTim.Instance               = VSO_LCD_BL_TIM;
    g_vsoBacklightTim.Init.Prescaler         = 47u;
    g_vsoBacklightTim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    g_vsoBacklightTim.Init.Period            = 99u;
    g_vsoBacklightTim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    g_vsoBacklightTim.Init.RepetitionCounter = 0u;
    g_vsoBacklightTim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;

    if (HAL_TIM_PWM_Init(&g_vsoBacklightTim) != HAL_OK)
    {
        return false;
    }

    TIM_OC_InitTypeDef oc = { 0 };
    oc.OCMode       = TIM_OCMODE_PWM1;
    oc.Pulse        = (initial_pct > 100u) ? 100u : initial_pct;
    oc.OCPolarity   = TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity  = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode   = TIM_OCFAST_DISABLE;
    oc.OCIdleState  = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;

    if (HAL_TIM_PWM_ConfigChannel(&g_vsoBacklightTim, &oc, VSO_LCD_BL_TIM_CHANNEL) != HAL_OK)
    {
        return false;
    }

    return HAL_TIM_PWM_Start(&g_vsoBacklightTim, VSO_LCD_BL_TIM_CHANNEL) == HAL_OK;
}

void vso_backlight_set(uint8_t percent)
{
    uint32_t duty = (percent > 100u) ? 100u : (uint32_t)percent;
    __HAL_TIM_SET_COMPARE(&g_vsoBacklightTim, VSO_LCD_BL_TIM_CHANNEL, duty);
}
