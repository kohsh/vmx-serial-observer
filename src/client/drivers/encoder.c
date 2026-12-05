/**
 * @file encoder.c
 * @brief STM32F411CE TIM3/TIM4 hardware quadrature + GPIO pushbutton debouncer.
 */
#include "encoder.h"
#include "board_pinout.h"

#include <string.h>

/* ==== Globals & State ==================================================== */

TIM_HandleTypeDef g_vsoEnc1Tim = { 0 };
TIM_HandleTypeDef g_vsoEnc2Tim = { 0 };

typedef struct enc_axis
{
    uint16_t last_cnt;
    int32_t  accum;
} enc_axis_t;

typedef struct btn_state
{
    bool     raw_prev;
    bool     stable_pressed;
    bool     long_fired;
    uint32_t debounce_ms;
    uint32_t hold_ms;
} btn_state_t;

static enc_axis_t  s_enc1 = { 0 };
static enc_axis_t  s_enc2 = { 0 };
static btn_state_t s_btn1 = { 0 };
static btn_state_t s_btn2 = { 0 };

/* ==== Internal Helpers =================================================== */

static bool init_encoder_timer(TIM_HandleTypeDef *htim, TIM_TypeDef *instance)
{
    htim->Instance               = instance;
    htim->Init.Prescaler         = 0u;
    htim->Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim->Init.Period            = 0xFFFFu;
    htim->Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    TIM_Encoder_InitTypeDef enc = { 0 };
    enc.EncoderMode  = TIM_ENCODERMODE_TI12;
    enc.IC1Polarity  = TIM_ICPOLARITY_RISING;
    enc.IC1Selection = TIM_ICSELECTION_DIRECTTI;
    enc.IC1Prescaler = TIM_ICPSC_DIV1;
    enc.IC1Filter    = 0x06u; /* Light digital glitch filter */
    enc.IC2Polarity  = TIM_ICPOLARITY_RISING;
    enc.IC2Selection = TIM_ICSELECTION_DIRECTTI;
    enc.IC2Prescaler = TIM_ICPSC_DIV1;
    enc.IC2Filter    = 0x06u;

    if (HAL_TIM_Encoder_Init(htim, &enc) != HAL_OK)
    {
        return false;
    }

    __HAL_TIM_SET_COUNTER(htim, 0u);
    return HAL_TIM_Encoder_Start(htim, TIM_CHANNEL_ALL) == HAL_OK;
}

static int16_t sample_detents(TIM_HandleTypeDef *htim, enc_axis_t *axis)
{
    uint16_t now   = (uint16_t)__HAL_TIM_GET_COUNTER(htim);
    int16_t  delta = (int16_t)(now - axis->last_cnt);
    axis->last_cnt = now;
    axis->accum   += (int32_t)delta;

    int16_t detents = (int16_t)(axis->accum / VSO_ENC_COUNTS_PER_DETENT);
    axis->accum    -= (int32_t)detents * VSO_ENC_COUNTS_PER_DETENT;
    return detents;
}

static void poll_button(
    btn_state_t           *btn,
    bool                   raw_pressed,
    uint32_t               dt_ms,
    vso_input_event_kind_t short_kind,
    vso_input_event_kind_t long_kind,
    vso_input_event_t     *out_events,
    size_t                *out_count,
    size_t                 max_events)
{
    if (raw_pressed != btn->raw_prev)
    {
        btn->raw_prev    = raw_pressed;
        btn->debounce_ms = 0u;
    }
    else if (btn->debounce_ms < VSO_BTN_DEBOUNCE_MS)
    {
        btn->debounce_ms += dt_ms;
    }

    if (btn->debounce_ms >= VSO_BTN_DEBOUNCE_MS && raw_pressed != btn->stable_pressed)
    {
        btn->stable_pressed = raw_pressed;
        if (raw_pressed)
        {
            btn->hold_ms    = 0u;
            btn->long_fired = false;
        }
        else
        {
            /* Emit short-press on release if long-press did not already trigger. */
            if (!btn->long_fired && short_kind != VSO_INPUT_NONE && *out_count < max_events)
            {
                out_events[*out_count].kind  = short_kind;
                out_events[*out_count].delta = 0;
                (*out_count)++;
            }
            btn->hold_ms    = 0u;
            btn->long_fired = false;
        }
    }

    if (btn->stable_pressed && !btn->long_fired && long_kind != VSO_INPUT_NONE)
    {
        btn->hold_ms += dt_ms;
        if (btn->hold_ms >= VSO_BTN_LONG_PRESS_MS)
        {
            btn->long_fired = true;
            if (*out_count < max_events)
            {
                out_events[*out_count].kind  = long_kind;
                out_events[*out_count].delta = 0;
                (*out_count)++;
            }
        }
    }
}

/* ==== Public Functions =================================================== */

bool vso_encoder_init(void)
{
    memset(&s_enc1, 0, sizeof(s_enc1));
    memset(&s_enc2, 0, sizeof(s_enc2));
    memset(&s_btn1, 0, sizeof(s_btn1));
    memset(&s_btn2, 0, sizeof(s_btn2));

    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* Configure Encoder 1 & 2 pushbuttons (active-low with internal pull-up). */
    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin   = VSO_ENC1_SW_PIN | VSO_ENC2_SW_PIN;
    gpio.Mode  = GPIO_MODE_INPUT;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(VSO_ENC1_SW_PORT, &gpio);

    if (!init_encoder_timer(&g_vsoEnc1Tim, VSO_ENC1_TIM))
    {
        return false;
    }
    if (!init_encoder_timer(&g_vsoEnc2Tim, VSO_ENC2_TIM))
    {
        return false;
    }

    s_enc1.last_cnt = (uint16_t)__HAL_TIM_GET_COUNTER(&g_vsoEnc1Tim);
    s_enc2.last_cnt = (uint16_t)__HAL_TIM_GET_COUNTER(&g_vsoEnc2Tim);
    return true;
}

size_t vso_encoder_poll(
    uint32_t           dt_ms,
    vso_input_event_t *out_events,
    size_t             max_events)
{
    if (out_events == NULL || max_events == 0u)
    {
        return 0u;
    }

    size_t count = 0u;

    int16_t d1 = sample_detents(&g_vsoEnc1Tim, &s_enc1);
    if (d1 != 0 && count < max_events)
    {
        out_events[count].kind  = VSO_INPUT_NAV_DELTA;
        out_events[count].delta = d1;
        count++;
    }

    int16_t d2 = sample_detents(&g_vsoEnc2Tim, &s_enc2);
    if (d2 != 0 && count < max_events)
    {
        out_events[count].kind  = VSO_INPUT_VOL_DELTA;
        out_events[count].delta = d2;
        count++;
    }

    bool sw1_pressed = (HAL_GPIO_ReadPin(VSO_ENC1_SW_PORT, VSO_ENC1_SW_PIN) == GPIO_PIN_RESET);
    bool sw2_pressed = (HAL_GPIO_ReadPin(VSO_ENC2_SW_PORT, VSO_ENC2_SW_PIN) == GPIO_PIN_RESET);

    poll_button(&s_btn1, sw1_pressed, dt_ms, VSO_INPUT_MUTE_PRESS, VSO_INPUT_NONE,
                out_events, &count, max_events);
    poll_button(&s_btn2, sw2_pressed, dt_ms, VSO_INPUT_MODE_PRESS, VSO_INPUT_MODE_LONG_PRESS,
                out_events, &count, max_events);

    return count;
}
