/**
 * @file stm32f4xx_it.c
 * @ingroup vso_client_firmware
 * @brief STM32F411CE exception and peripheral interrupt handlers (FreeRTOS owns SVC/PendSV/SysTick).
 */
#include "drivers/serial_uart.h"
#include "drivers/serial_usb.h"
#include "drivers/st7789.h"

#include <stm32f4xx_hal.h>

extern TIM_HandleTypeDef htim11;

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
    HAL_TIM_IRQHandler(&htim11);
}

void USART1_IRQHandler(void)
{
    vso_serial_uart_irq_handler();
}

void DMA2_Stream3_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&g_vsoSpiTxDma);
}

void SPI1_IRQHandler(void)
{
    HAL_SPI_IRQHandler(&g_vsoSpi);
}

void OTG_FS_IRQHandler(void)
{
    HAL_PCD_IRQHandler(&g_vsoPcd);
}
