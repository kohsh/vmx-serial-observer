/**
 * @file board_irqs.c
 * @ingroup vso_client_firmware
 * @brief WeAct STM32F411CEU6 Black Pill ARM Cortex-M vector bridges forwarding
 *        IRQs to device-owned HAL objects in `gVsoSystem`.
 *
 * Contains zero STM32 headers and zero FreeRTOS headers; bridges fixed
 * `void(void)` hardware interrupt vectors and the board timebase hook directly
 * into `vso::client_hal`.
 */

/* ==== Application Includes ================================================ */
#include "board_pinout.h"
#include "system_context.h"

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

bool vsoBoardGetTimebase(vsoHalTimebaseObj_t   **ppOutObj,
                         vsoHalTimebaseConfig_t *pOutCfg)
{
    if (ppOutObj == NULL || pOutCfg == NULL)
    {
        return false;
    }
    *ppOutObj        = &gVsoSystem.timebase;
    pOutCfg->timerId = VSO_TIMEBASE_TIMER;
    pOutCfg->tickHz  = VSO_TIMEBASE_TICK_HZ;
    return true;
}

// NOLINTNEXTLINE(readability-identifier-naming)
void NMI_Handler(void)
{
    for (;;)
    {
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
void HardFault_Handler(void)
{
    for (;;)
    {
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
void MemManage_Handler(void)
{
    for (;;)
    {
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
void BusFault_Handler(void)
{
    for (;;)
    {
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
void UsageFault_Handler(void)
{
    for (;;)
    {
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
void DebugMon_Handler(void)
{
}

// NOLINTNEXTLINE(readability-identifier-naming)
void TIM1_TRG_COM_TIM11_IRQHandler(void)
{
    vsoHalTimebaseIrqHandler(&gVsoSystem.timebase);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void USART1_IRQHandler(void)
{
    vsoSerialUartIrqHandler(&gVsoSystem.devices.serialUart);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void DMA2_Stream3_IRQHandler(void)
{
    vsoSt7789DmaTxIrqHandler(&gVsoSystem.devices.display);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void SPI1_IRQHandler(void)
{
    vsoSt7789SpiIrqHandler(&gVsoSystem.devices.display);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void OTG_FS_IRQHandler(void)
{
    vsoSerialUsbIrqHandler(&gVsoSystem.devices.serialUsb);
}
