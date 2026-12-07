/**
 * @file stm32_system.c
 * @brief STM32F411CE system init, PLL clock translation, tick, and halt implementation.
 */
#include <vso/client_hal/system.h>

#include <stm32f4xx_hal.h>

static uint32_t map_pll_p(uint32_t p)
{
    switch (p)
    {
        case 2u: return RCC_PLLP_DIV2;
        case 4u: return RCC_PLLP_DIV4;
        case 6u: return RCC_PLLP_DIV6;
        case 8u: return RCC_PLLP_DIV8;
        default: return RCC_PLLP_DIV2;
    }
}

static uint32_t map_ahb_div(uint32_t d)
{
    switch (d)
    {
        case 1u:   return RCC_SYSCLK_DIV1;
        case 2u:   return RCC_SYSCLK_DIV2;
        case 4u:   return RCC_SYSCLK_DIV4;
        case 8u:   return RCC_SYSCLK_DIV8;
        case 16u:  return RCC_SYSCLK_DIV16;
        default:   return RCC_SYSCLK_DIV1;
    }
}

static uint32_t map_apb_div(uint32_t d)
{
    switch (d)
    {
        case 1u:  return RCC_HCLK_DIV1;
        case 2u:  return RCC_HCLK_DIV2;
        case 4u:  return RCC_HCLK_DIV4;
        case 8u:  return RCC_HCLK_DIV8;
        case 16u: return RCC_HCLK_DIV16;
        default:  return RCC_HCLK_DIV1;
    }
}

static uint32_t map_flash_latency(uint32_t ws)
{
    switch (ws)
    {
        case 0u: return FLASH_LATENCY_0;
        case 1u: return FLASH_LATENCY_1;
        case 2u: return FLASH_LATENCY_2;
        case 3u: return FLASH_LATENCY_3;
        case 4u: return FLASH_LATENCY_4;
        case 5u: return FLASH_LATENCY_5;
        default: return FLASH_LATENCY_3;
    }
}

static uint32_t map_voltage_scale(uint32_t scale)
{
    switch (scale)
    {
        case 1u: return PWR_REGULATOR_VOLTAGE_SCALE1;
        case 2u: return PWR_REGULATOR_VOLTAGE_SCALE2;
        case 3u: return PWR_REGULATOR_VOLTAGE_SCALE3;
        default: return PWR_REGULATOR_VOLTAGE_SCALE1;
    }
}

void HAL_MspInit(void)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
}

bool vso_hal_system_init(void)
{
    return HAL_Init() == HAL_OK;
}

bool vso_hal_system_clock_init(const vso_hal_clock_config_t *cfg)
{
    if (cfg == NULL)
    {
        return false;
    }

    RCC_OscInitTypeDef rccOscInit = { 0 };
    RCC_ClkInitTypeDef rccClkInit = { 0 };

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(map_voltage_scale(cfg->voltage_scale));

    rccOscInit.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    rccOscInit.HSEState       = RCC_HSE_ON;
    rccOscInit.PLL.PLLState   = RCC_PLL_ON;
    rccOscInit.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    rccOscInit.PLL.PLLM       = cfg->pll_m;
    rccOscInit.PLL.PLLN       = cfg->pll_n;
    rccOscInit.PLL.PLLP       = map_pll_p(cfg->pll_p);
    rccOscInit.PLL.PLLQ       = cfg->pll_q;
    if (HAL_RCC_OscConfig(&rccOscInit) != HAL_OK)
    {
        return false;
    }

    rccClkInit.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    rccClkInit.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    rccClkInit.AHBCLKDivider  = map_ahb_div(cfg->ahb_div);
    rccClkInit.APB1CLKDivider = map_apb_div(cfg->apb1_div);
    rccClkInit.APB2CLKDivider = map_apb_div(cfg->apb2_div);
    if (HAL_RCC_ClockConfig(&rccClkInit, map_flash_latency(cfg->flash_wait_states)) != HAL_OK)
    {
        return false;
    }

    __HAL_RCC_GPIOH_CLK_ENABLE();
    return true;
}

uint32_t vso_hal_system_get_tick_ms(void)
{
    return HAL_GetTick();
}

void vso_hal_system_delay_ms(uint32_t ms)
{
    HAL_Delay(ms);
}

void vso_hal_system_halt(void)
{
    __disable_irq();
    while (1) {}
}
