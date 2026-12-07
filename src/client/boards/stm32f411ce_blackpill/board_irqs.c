/**
 * @file board_irqs.c
 * @ingroup vso_client_firmware
 * @brief WeAct STM32F411CEU6 Black Pill ARM Cortex-M vector bridges forwarding IRQs
 *        to device-owned HAL objects in `g_vso_system`.
 *
 * Contains zero STM32 headers and zero FreeRTOS headers; bridges fixed void(void) hardware
 * interrupt vectors and the board timebase hook directly into `vso::hal`.
 */
#include "board_pinout.h"
#include "system_context.h"

/* Forward declarations for ARM Cortex-M exception and peripheral IRQ handlers. */
void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void DebugMon_Handler(void);
void TIM1_TRG_COM_TIM11_IRQHandler(void);
void USART1_IRQHandler(void);
void DMA2_Stream3_IRQHandler(void);
void SPI1_IRQHandler(void);
void OTG_FS_IRQHandler(void);

/* ==== Board Timebase Hook ================================================ */

bool vso_board_get_timebase(
    vso_hal_timebase_obj_t    **out_obj,
    vso_hal_timebase_config_t  *out_cfg)
{
    if (out_obj == NULL || out_cfg == NULL)
    {
        return false;
    }
    *out_obj          = &g_vso_system.timebase;
    out_cfg->timer_id = VSO_TIMEBASE_TIMER;
    out_cfg->tick_hz  = VSO_TIMEBASE_TICK_HZ;
    return true;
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
    vso_hal_timebase_irq_handler(&g_vso_system.timebase);
}

void USART1_IRQHandler(void)
{
    vso_hal_uart_irq_handler(&g_vso_system.devices.serial_uart.hal);
}

void DMA2_Stream3_IRQHandler(void)
{
    vso_hal_spi_dma_tx_irq_handler(&g_vso_system.devices.display.spi);
}

void SPI1_IRQHandler(void)
{
    vso_hal_spi_irq_handler(&g_vso_system.devices.display.spi);
}

void OTG_FS_IRQHandler(void)
{
    vso_hal_usb_pcd_irq_handler(&g_vso_system.devices.serial_usb.pcd);
}
