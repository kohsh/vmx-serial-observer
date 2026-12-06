/**
 * @file hal_clock.c
 * @brief STM32F411CE HSE/PLL clock configuration implementation (zero globals).
 */
#include "hal_clock.h"

bool vso_stm32_clock_init(const vso_stm32_clock_config_t *cfg)
{
    if (cfg == NULL)
    {
        return false;
    }

    RCC_OscInitTypeDef rccOscInit = { 0 };
    RCC_ClkInitTypeDef rccClkInit = { 0 };

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(cfg->voltage_scaling);

    rccOscInit.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    rccOscInit.HSEState       = RCC_HSE_ON;
    rccOscInit.PLL.PLLState   = RCC_PLL_ON;
    rccOscInit.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    rccOscInit.PLL.PLLM       = cfg->pll_m;
    rccOscInit.PLL.PLLN       = cfg->pll_n;
    rccOscInit.PLL.PLLP       = cfg->pll_p;
    rccOscInit.PLL.PLLQ       = cfg->pll_q;
    if (HAL_RCC_OscConfig(&rccOscInit) != HAL_OK)
    {
        return false;
    }

    rccClkInit.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    rccClkInit.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    rccClkInit.AHBCLKDivider  = cfg->ahb_divider;
    rccClkInit.APB1CLKDivider = cfg->apb1_divider;
    rccClkInit.APB2CLKDivider = cfg->apb2_divider;
    return HAL_RCC_ClockConfig(&rccClkInit, cfg->flash_latency) == HAL_OK;
}
