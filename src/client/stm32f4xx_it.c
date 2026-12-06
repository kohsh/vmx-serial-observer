/**
 * @file stm32f4xx_it.c
 * @ingroup vso_client_firmware
 * @brief Thin Cortex-M4F NVIC vector & STM32CubeF4 weak tick bridge into `g_vso_system.hal`.
 *
 * ARM interrupt vectors and weak `HAL_InitTick` / `HAL_SuspendTick` / `HAL_ResumeTick`
 * hooks have fixed C signatures; this file is the sole board-level bridge forwarding
 * each interrupt immediately by pointer into the stateless `src/client/hal/` layer.
 */
#include "board_pinout.h"
#include "system_context.h"

#include <stm32f4xx_hal.h>

/* ==== STM32CubeF4 Core MSP & TIM11 Tick Weak Overrides =================== */

void HAL_MspInit(void)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
}

HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    const vso_stm32_timebase_config_t tb_cfg = {
        .instance = TIM11,
        .irqn     = TIM1_TRG_COM_TIM11_IRQn,
        .tick_hz  = 1000u
    };
    return vso_stm32_timebase_init(&g_vso_system.hal.timebase, &tb_cfg, TickPriority);
}

void HAL_SuspendTick(void)
{
    vso_stm32_timebase_suspend(&g_vso_system.hal.timebase);
}

void HAL_ResumeTick(void)
{
    vso_stm32_timebase_resume(&g_vso_system.hal.timebase);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim == &g_vso_system.hal.timebase.htim)
    {
        HAL_IncTick();
    }
}

/* ==== Processor Exception Handlers ======================================= */

void NMI_Handler(void)
{
    while (1) {}
}

void HardFault_Handler(void)
{
    while (1) {}
}

void MemManage_Handler(void)
{
    while (1) {}
}

void BusFault_Handler(void)
{
    while (1) {}
}

void UsageFault_Handler(void)
{
    while (1) {}
}

void DebugMon_Handler(void)
{
}

/* ==== Peripheral Interrupt Handlers ====================================== */

void TIM1_TRG_COM_TIM11_IRQHandler(void)
{
    vso_stm32_timebase_irq_handler(&g_vso_system.hal.timebase);
}

void USART1_IRQHandler(void)
{
    vso_stm32_uart_irq_handler(&g_vso_system.hal.uart);
}

void DMA2_Stream3_IRQHandler(void)
{
    vso_stm32_spi_dma_tx_irq_handler(&g_vso_system.hal.lcd_spi);
}

void SPI1_IRQHandler(void)
{
    vso_stm32_spi_irq_handler(&g_vso_system.hal.lcd_spi);
}

void OTG_FS_IRQHandler(void)
{
    vso_stm32_usb_pcd_irq_handler(&g_vso_system.hal.usb_pcd);
}
