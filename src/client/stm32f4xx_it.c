/**
 * @file stm32f4xx_it.c
 * @brief STM32F411CE exception and peripheral interrupt handlers (FreeRTOS owns SVC/PendSV/SysTick).
 */

/* ==== Includes =========================================================== */
#include "stm32f4xx_hal.h"

/* ==== External variables ================================================= */
extern UART_HandleTypeDef uartHandle;
extern TIM_HandleTypeDef  htim11;

/* ==== Processor interrupt and exception handlers ========================= */

void NMI_Handler(void)
{
    while (1)
    {
    }
}

void HardFault_Handler(void)
{
    while (1)
    {
    }
}

void MemManage_Handler(void)
{
    while (1)
    {
    }
}

void BusFault_Handler(void)
{
    while (1)
    {
    }
}

void UsageFault_Handler(void)
{
    while (1)
    {
    }
}

void DebugMon_Handler(void)
{
}

/*
 * Note: SVC_Handler, PendSV_Handler, and SysTick_Handler are provided directly
 * by FreeRTOS port.c via the CMSIS vector mappings in FreeRTOSConfig.h.
 */

/* ==== Peripheral interrupt handlers ====================================== */

void TIM1_TRG_COM_TIM11_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim11);
}

void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&uartHandle);
}
