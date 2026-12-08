/**
 * @file board_irqs.c
 * @ingroup vso_client_firmware
 * @brief WeAct STM32F411CEU6 Black Pill ARM Cortex-M vector bridges forwarding
 *        IRQs to bound HAL/driver targets via `vsoBoardBindIrqTargets()`.
 *
 * Contains zero STM32 headers, zero FreeRTOS headers, and zero dependencies on
 * `vso::client_core` or `vso::client_os_if`.
 */

/* ==== Application Includes ================================================ */
#include "board.h"
#include "board_pinout.h"

/* ==== Library Includes ==================================================== */
#include <vso/drivers/serial_uart.h>
#include <vso/drivers/serial_usb.h>
#include <vso/drivers/st7789.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Variables ==================================================== */

static vsoBoardIrqTargets_t s_irqTargets = {0};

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
vsoBoardBindIrqTargets
(
    const vsoBoardIrqTargets_t *pTargets
)
{
    if (pTargets == NULL)
    {
        s_irqTargets = (vsoBoardIrqTargets_t){0};
        return;
    }
    s_irqTargets = *pTargets;
}

bool
vsoBoardGetTimebase
(
    vsoHalTimebaseObj_t   **ppOutObj,
    vsoHalTimebaseConfig_t *pOutCfg
)
{
    if (ppOutObj == NULL || pOutCfg == NULL || s_irqTargets.pTimebase == NULL)
    {
        return false;
    }
    *ppOutObj        = s_irqTargets.pTimebase;
    pOutCfg->timerId = VSO_TIMEBASE_TIMER;
    pOutCfg->tickHz  = VSO_TIMEBASE_TICK_HZ;
    return true;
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
        vsoHalTimebaseIrqHandler(s_irqTargets.pTimebase);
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
        vsoSerialUartIrqHandler(s_irqTargets.pSerialUart);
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
        vsoSt7789DmaTxIrqHandler(s_irqTargets.pDisplay);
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
        vsoSt7789SpiIrqHandler(s_irqTargets.pDisplay);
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
        vsoSerialUsbIrqHandler(s_irqTargets.pSerialUsb);
    }
}

// NOLINTEND(readability-identifier-naming)
