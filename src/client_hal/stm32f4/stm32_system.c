/**
 * @file stm32_system.c
 * @brief STM32F411CE system init, PLL clock translation, tick, and halt
 *        implementation.
 */

/* ==== Application Includes ================================================ */
#include <vso/client_hal/system.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Forward Declarations ================================================ */

static uint32_t s_mapPllP(uint32_t pllP);
static uint32_t s_mapAhbDiv(uint32_t div);
static uint32_t s_mapApbDiv(uint32_t div);
static uint32_t s_mapFlashLatency(uint32_t waitStates);
static uint32_t s_mapVoltageScale(uint32_t scale);

/* ==== Public Function Implementations ===================================== */

// NOLINTBEGIN(readability-identifier-naming)
void
HAL_MspInit
(
    void
)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
}
// NOLINTEND(readability-identifier-naming)

bool
vsoHalSystemInit
(
    void
)
{
    return HAL_Init() == HAL_OK;
}

bool
vsoHalSystemClockInit
(
    const vsoHalClockConfig_t *pCfg
)
{
    if (pCfg == NULL)
    {
        return false;
    }

    RCC_OscInitTypeDef rccOscInit = {0};
    RCC_ClkInitTypeDef rccClkInit = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(s_mapVoltageScale(pCfg->voltageScale));

    rccOscInit.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    rccOscInit.HSEState       = RCC_HSE_ON;
    rccOscInit.PLL.PLLState   = RCC_PLL_ON;
    rccOscInit.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    rccOscInit.PLL.PLLM       = pCfg->pllM;
    rccOscInit.PLL.PLLN       = pCfg->pllN;
    rccOscInit.PLL.PLLP       = s_mapPllP(pCfg->pllP);
    rccOscInit.PLL.PLLQ       = pCfg->pllQ;
    if (HAL_RCC_OscConfig(&rccOscInit) != HAL_OK)
    {
        return false;
    }

    rccClkInit.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    rccClkInit.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    rccClkInit.AHBCLKDivider  = s_mapAhbDiv(pCfg->ahbDiv);
    rccClkInit.APB1CLKDivider = s_mapApbDiv(pCfg->apb1Div);
    rccClkInit.APB2CLKDivider = s_mapApbDiv(pCfg->apb2Div);
    if (HAL_RCC_ClockConfig(
            &rccClkInit, s_mapFlashLatency(pCfg->flashWaitStates)
        ) != HAL_OK)
    {
        return false;
    }

    __HAL_RCC_GPIOH_CLK_ENABLE();
    return true;
}

uint32_t
vsoHalSystemGetTickMs
(
    void
)
{
    return HAL_GetTick();
}

void
vsoHalSystemDelayMs
(
    uint32_t ms
)
{
    HAL_Delay(ms);
}

void
vsoHalSystemHalt
(
    void
)
{
    __disable_irq();
    while (true)
    {
    }
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_mapPllP
(
    uint32_t pllP
)
{
    switch (pllP)
    {
        case 2U: return RCC_PLLP_DIV2;
        case 4U: return RCC_PLLP_DIV4;
        case 6U: return RCC_PLLP_DIV6;
        case 8U: return RCC_PLLP_DIV8;
        default: return RCC_PLLP_DIV2;
    }
}

static uint32_t
s_mapAhbDiv
(
    uint32_t div
)
{
    switch (div)
    {
        case 1U: return RCC_SYSCLK_DIV1;
        case 2U: return RCC_SYSCLK_DIV2;
        case 4U: return RCC_SYSCLK_DIV4;
        case 8U: return RCC_SYSCLK_DIV8;
        case 16U: return RCC_SYSCLK_DIV16;
        default: return RCC_SYSCLK_DIV1;
    }
}

static uint32_t
s_mapApbDiv
(
    uint32_t div
)
{
    switch (div)
    {
        case 1U: return RCC_HCLK_DIV1;
        case 2U: return RCC_HCLK_DIV2;
        case 4U: return RCC_HCLK_DIV4;
        case 8U: return RCC_HCLK_DIV8;
        case 16U: return RCC_HCLK_DIV16;
        default: return RCC_HCLK_DIV1;
    }
}

static uint32_t
s_mapFlashLatency
(
    uint32_t waitStates
)
{
    switch (waitStates)
    {
        case 0U: return FLASH_LATENCY_0;
        case 1U: return FLASH_LATENCY_1;
        case 2U: return FLASH_LATENCY_2;
        case 3U: return FLASH_LATENCY_3;
        case 4U: return FLASH_LATENCY_4;
        case 5U: return FLASH_LATENCY_5;
        default: return FLASH_LATENCY_3;
    }
}

static uint32_t
s_mapVoltageScale
(
    uint32_t scale
)
{
    switch (scale)
    {
        case 1U: return PWR_REGULATOR_VOLTAGE_SCALE1;
        case 2U: return PWR_REGULATOR_VOLTAGE_SCALE2;
        case 3U: return PWR_REGULATOR_VOLTAGE_SCALE3;
        default: return PWR_REGULATOR_VOLTAGE_SCALE1;
    }
}
