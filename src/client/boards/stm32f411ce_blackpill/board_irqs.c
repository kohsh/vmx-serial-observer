/**
 * @file board_irqs.c
 * @ingroup vmxdeck_client_firmware
 * @brief WeAct STM32F411CEU6 Black Pill ARM Cortex-M vector bridges forwarding
 *        IRQs to bound HAL/driver targets via `vmxDeckBoardBindIrqTargets()`.
 *
 * Contains zero STM32 headers, zero FreeRTOS headers, and zero dependencies on
 * `vmxdeck::client_core` or `vmxdeck::client_os_if`.
 */

/* ==== Application Includes ================================================ */
#include "board.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/drivers/serial_uart.h>
#include <vmxdeck/drivers/serial_usb.h>
#include <vmxdeck/drivers/st7789.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Variables ==================================================== */

static vmxDeckBoardIrqTargets_t s_irqTargets = {0};

/* ==== Forward Declarations ================================================ */

/*
 * Forward declarations for ARM Cortex-M weak vector overrides linked by the
 * startup vector table.
 */
// NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage)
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
// NOLINTEND(readability-identifier-naming,misc-use-internal-linkage)

/* ==== Public Function Implementations ===================================== */

void
vmxDeckBoardBindIrqTargets
(
    const vmxDeckBoardIrqTargets_t *pTargets
)
{
    if (pTargets == NULL)
    {
        s_irqTargets = (vmxDeckBoardIrqTargets_t){0};
        return;
    }
    s_irqTargets = *pTargets;
}

// NOLINTBEGIN(readability-identifier-naming)

void
NMI_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
HardFault_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
MemManage_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
BusFault_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
UsageFault_Handler
(
    void
)
{
    for (;;)
    {
    }
}

void
DebugMon_Handler
(
    void
)
{
}

void
TIM1_TRG_COM_TIM11_IRQHandler
(
    void
)
{
    if (s_irqTargets.pTimebase != NULL)
    {
        vmxDeckHalTimebaseIrqHandler(s_irqTargets.pTimebase);
    }
}

void
USART1_IRQHandler
(
    void
)
{
    if (s_irqTargets.pSerialUart != NULL)
    {
        vmxDeckSerialUartIrqHandler(s_irqTargets.pSerialUart);
    }
}

void
DMA2_Stream3_IRQHandler
(
    void
)
{
    if (s_irqTargets.pDisplay != NULL)
    {
        vmxDeckSt7789DmaTxIrqHandler(s_irqTargets.pDisplay);
    }
}

void
SPI1_IRQHandler
(
    void
)
{
    if (s_irqTargets.pDisplay != NULL)
    {
        vmxDeckSt7789SpiIrqHandler(s_irqTargets.pDisplay);
    }
}

void
OTG_FS_IRQHandler
(
    void
)
{
    if (s_irqTargets.pSerialUsb != NULL)
    {
        vmxDeckSerialUsbIrqHandler(s_irqTargets.pSerialUsb);
    }
}

// NOLINTEND(readability-identifier-naming)
