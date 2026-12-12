/**
 * @file stm32_quad_timer.c
 * @brief STM32F4 hardware quadrature timer HAL implementation (opaque handle,
 *        zero globals).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_hal/quad_timer.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32QuadTimer
{
    TIM_HandleTypeDef htim;
} stm32QuadTimer_t;

_Static_assert(
    sizeof(stm32QuadTimer_t) <= VMXDECK_HAL_QUAD_TIMER_STORAGE_SIZE,
    "VMXDECK_HAL_QUAD_TIMER_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32QuadTimer_t) <= 8U,
    "stm32QuadTimer_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(vmxDeckHalQuadTimerObj_t, storage) % 8U) == 0U,
    "vmxDeckHalQuadTimerObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static TIM_TypeDef *s_mapQuadTimer(uint8_t timerId);
static void         s_enableQuadTimerClk(uint8_t timerId);
static bool         s_quadStart(void *pCtx);
static uint16_t     s_quadGetCount(void *pCtx);
static void         s_quadSetCount(void *pCtx, uint16_t count);

/* ==== Static Constants ==================================================== */

static const vmxDeckHalQuadTimerOps_t stm32QuadTimerOps = {
    .start    = s_quadStart,
    .getCount = s_quadGetCount,
    .setCount = s_quadSetCount,
};

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckHalQuadTimerCreate
(
    vmxDeckHalQuadTimerObj_t          *pObj,
    const vmxDeckHalQuadTimerConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    TIM_TypeDef *pTimInst = s_mapQuadTimer(pCfg->timerId);
    if (pTimInst == NULL)
    {
        return false;
    }

    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));

    s_enableQuadTimerClk(pCfg->timerId);
    if (!vmxDeckHalGpioConfigureAf(&pCfg->pinA) ||
        !vmxDeckHalGpioConfigureAf(&pCfg->pinB))
    {
        return false;
    }

    pHw->htim.Instance               = pTimInst;
    pHw->htim.Init.Prescaler         = 0U;
    pHw->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    pHw->htim.Init.Period            = 0xFFFFU;
    pHw->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    pHw->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    TIM_Encoder_InitTypeDef enc = {0};
    enc.EncoderMode             = TIM_ENCODERMODE_TI12;
    enc.IC1Polarity             = TIM_ICPOLARITY_RISING;
    enc.IC1Selection            = TIM_ICSELECTION_DIRECTTI;
    enc.IC1Prescaler            = TIM_ICPSC_DIV1;
    enc.IC1Filter               = pCfg->icFilter;
    enc.IC2Polarity             = TIM_ICPOLARITY_RISING;
    enc.IC2Selection            = TIM_ICSELECTION_DIRECTTI;
    enc.IC2Prescaler            = TIM_ICPSC_DIV1;
    enc.IC2Filter               = pCfg->icFilter;

    if (HAL_TIM_Encoder_Init(&pHw->htim, &enc) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32QuadTimerOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static TIM_TypeDef *
s_mapQuadTimer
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
        default: return NULL;
    }
}

static void
s_enableQuadTimerClk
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
        default: break;
    }
}

static bool
s_quadStart
(
    void *pCtx
)
{
    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_Encoder_Start(&pHw->htim, TIM_CHANNEL_ALL) == HAL_OK;
}

static uint16_t
s_quadGetCount
(
    void *pCtx
)
{
    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return 0U;
    }
    return (uint16_t)__HAL_TIM_GET_COUNTER(&pHw->htim);
}

static void
s_quadSetCount
(
    void    *pCtx,
    uint16_t count
)
{
    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return;
    }
    __HAL_TIM_SET_COUNTER(&pHw->htim, count);
}
