/**
 * @file stm32_pwm.c
 * @brief STM32F4 Timer PWM channel HAL implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_hal/pwm.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Pwm
{
    TIM_HandleTypeDef htim;
    uint32_t          channel;
} stm32Pwm_t;

_Static_assert(
    sizeof(stm32Pwm_t) <= VMXDECK_HAL_PWM_STORAGE_SIZE,
    "VMXDECK_HAL_PWM_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Pwm_t) <= 8U,
    "stm32Pwm_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(vmxDeckHalPwmObj_t, storage) % 8U) == 0U,
    "vmxDeckHalPwmObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static TIM_TypeDef *s_mapPwmTimer(uint8_t timerId);
static void         s_enablePwmTimerClk(uint8_t timerId);
static uint32_t     s_mapPwmChannel(vmxDeckPwmChannel_t ch);
static bool         s_pwmStart(void *pCtx);
static void         s_pwmSetCompare(void *pCtx, uint32_t cmp);

/* ==== Static Constants ==================================================== */

static const vmxDeckHalPwmOps_t stm32PwmOps = {
    .start      = s_pwmStart,
    .setCompare = s_pwmSetCompare,
};

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckHalPwmCreate
(
    vmxDeckHalPwmObj_t          *pObj,
    const vmxDeckHalPwmConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    TIM_TypeDef *pTimInst = s_mapPwmTimer(pCfg->timerId);
    if (pTimInst == NULL)
    {
        return false;
    }

    stm32Pwm_t *pHw = (stm32Pwm_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->channel = s_mapPwmChannel(pCfg->channel);

    s_enablePwmTimerClk(pCfg->timerId);
    if (!vmxDeckHalGpioConfigureAf(&pCfg->pin))
    {
        return false;
    }

    pHw->htim.Instance               = pTimInst;
    pHw->htim.Init.Prescaler         = pCfg->prescaler;
    pHw->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    pHw->htim.Init.Period            = pCfg->period;
    pHw->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    pHw->htim.Init.RepetitionCounter = 0U;
    pHw->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;

    if (HAL_TIM_PWM_Init(&pHw->htim) != HAL_OK)
    {
        return false;
    }

    TIM_OC_InitTypeDef oc = {0};
    oc.OCMode             = TIM_OCMODE_PWM1;
    oc.Pulse              = 0U;
    oc.OCPolarity         = TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity        = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode         = TIM_OCFAST_DISABLE;
    oc.OCIdleState        = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState       = TIM_OCNIDLESTATE_RESET;

    if (HAL_TIM_PWM_ConfigChannel(&pHw->htim, &oc, pHw->channel) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32PwmOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static TIM_TypeDef *
s_mapPwmTimer
(
    uint8_t timerId
)
{
    switch (timerId)
    {
        case 1U: return TIM1;
        case 2U: return TIM2;
        case 3U: return TIM3;
        case 4U: return TIM4;
        case 5U: return TIM5;
        case 9U: return TIM9;
        case 10U: return TIM10;
        case 11U: return TIM11;
        default: return NULL;
    }
}

static void
s_enablePwmTimerClk
(
    uint8_t timerId
)
{
    switch (timerId)
    {
        case 1U: __HAL_RCC_TIM1_CLK_ENABLE(); break;
        case 2U: __HAL_RCC_TIM2_CLK_ENABLE(); break;
        case 3U: __HAL_RCC_TIM3_CLK_ENABLE(); break;
        case 4U: __HAL_RCC_TIM4_CLK_ENABLE(); break;
        case 5U: __HAL_RCC_TIM5_CLK_ENABLE(); break;
        case 9U: __HAL_RCC_TIM9_CLK_ENABLE(); break;
        case 10U: __HAL_RCC_TIM10_CLK_ENABLE(); break;
        case 11U: __HAL_RCC_TIM11_CLK_ENABLE(); break;
        default: break;
    }
}

static uint32_t
s_mapPwmChannel
(
    vmxDeckPwmChannel_t ch
)
{
    switch (ch)
    {
        case VMXDECK_PWM_CH_1: return TIM_CHANNEL_1;
        case VMXDECK_PWM_CH_2: return TIM_CHANNEL_2;
        case VMXDECK_PWM_CH_3: return TIM_CHANNEL_3;
        case VMXDECK_PWM_CH_4: return TIM_CHANNEL_4;
        default: return TIM_CHANNEL_1;
    }
}

static bool
s_pwmStart
(
    void *pCtx
)
{
    stm32Pwm_t *pHw = (stm32Pwm_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_PWM_Start(&pHw->htim, pHw->channel) == HAL_OK;
}

static void
s_pwmSetCompare
(
    void    *pCtx,
    uint32_t cmp
)
{
    stm32Pwm_t *pHw = (stm32Pwm_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return;
    }
    __HAL_TIM_SET_COMPARE(&pHw->htim, pHw->channel, cmp);
}
