/**
 * @file board.h
 * @brief Target-independent Board Support Package (BSP) configuration contract.
 *
 * Each concrete board package under `src/client/boards/<VMXDECK_BOARD>/` implements
 * `vmxDeckBoardGetConfig()` and `vmxDeckBoardBindIrqTargets()` (alongside its
 * board-specific interrupt vectors), keeping `main.c`, `system_context.c`, and
 * `tasks/task_*.c` 100% portable across MCUs and board revisions from different
 * vendors.
 *
 * @defgroup vmxdeck_client_firmware Embedded Client Firmware
 * @brief Board-agnostic embedded application built around a single global
 *        object tree (`vmxDeckSystem_t gVmxDeckSystem`), factory-backed
 *        @ref vmxdeck_client_hal and @ref vmxdeck_client_os libraries, standalone C11
 *        drivers, pluggable BSPs (`src/client/boards/<VMXDECK_BOARD>/`), and
 *        dedicated per-task translation units (`task_*.c`).
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_hal/gpio.h>
#include <vmxdeck/client_hal/pwm.h>
#include <vmxdeck/client_hal/quad_timer.h>
#include <vmxdeck/client_hal/spi.h>
#include <vmxdeck/client_hal/system.h>
#include <vmxdeck/client_hal/timebase.h>
#include <vmxdeck/client_hal/uart.h>
#include <vmxdeck/client_hal/usb_pcd.h>
#include <vmxdeck/drivers/display_types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

struct vmxDeckSerialUartDev;
struct vmxDeckSerialUsbDev;
struct vmxDeckSt7789Dev;

/**
 * @brief Device/HAL object pointers bound at boot so BSP interrupt handlers can
 *        dispatch hardware IRQs without coupling `vmxdeck::board` to `system_context.h`
 *        or `vmxdeck::client_core`.
 */
typedef struct vmxDeckBoardIrqTargets
{
    /** @brief System 1 kHz HAL timebase instance. */
    vmxDeckHalTimebaseObj_t *pTimebase;
    /** @brief Debug/Renode UART serial driver instance. */
    struct vmxDeckSerialUartDev *pSerialUart;
    /** @brief ST7789VW SPI+DMA display driver instance. */
    struct vmxDeckSt7789Dev *pDisplay;
    /** @brief USB CDC-ACM virtual COM port driver instance. */
    struct vmxDeckSerialUsbDev *pSerialUsb;
} vmxDeckBoardIrqTargets_t;

/**
 * @brief Complete immutable board hardware descriptor supplied by the active
 *        `VMXDECK_BOARD`.
 */
typedef struct vmxDeckBoardConfig
{
    /** @brief Short board name for UI diagnostics. */
    const char *pName;
    /** @brief Boot log banner string. */
    const char *pBootBanner;
    /** @brief Human-readable debug UART label. */
    const char *pDebugUartLabel;

    /** @brief System oscillator/PLL/bus clock config. */
    vmxDeckHalClockConfig_t clock;
    /** @brief Dedicated HAL 1 kHz tick timer config. */
    vmxDeckHalTimebaseConfig_t timebase;

    /** @brief Status LED GPIO config. */
    vmxDeckHalGpioConfig_t ledGpio;
    /** @brief True if LOW illuminates status LED. */
    bool bLedActiveLow;

    /** @brief UART hardware config (callbacks bound at init). */
    vmxDeckHalUartConfig_t uart;

    /** @brief Navigation encoder quadrature timer config. */
    vmxDeckHalQuadTimerConfig_t encNavTimer;
    /** @brief Navigation encoder pushbutton GPIO config. */
    vmxDeckHalGpioConfig_t encNavButton;
    /** @brief True for active-low navigation switch. */
    bool bEncNavActiveLow;

    /** @brief Volume encoder quadrature timer config. */
    vmxDeckHalQuadTimerConfig_t encVolTimer;
    /** @brief Volume encoder pushbutton GPIO config. */
    vmxDeckHalGpioConfig_t encVolButton;
    /** @brief True for active-low volume switch. */
    bool bEncVolActiveLow;

    /** @brief USB PCD hardware config (callbacks bound at init). */
    vmxDeckHalUsbPcdConfig_t usbPcd;
    /** @brief USB Vendor ID (`idVendor`). */
    uint16_t usbVid;
    /** @brief USB Product ID (`idProduct`). */
    uint16_t usbPid;

    /** @brief Backlight PWM timer & pin config. */
    vmxDeckHalPwmConfig_t backlightPwm;
    /** @brief PWM compare value for 100% brightness. */
    uint32_t backlightMaxCmp;
    /** @brief True if inverted PWM polarity. */
    bool bBacklightActiveLow;

    /** @brief LCD chip-select GPIO config. */
    vmxDeckHalGpioConfig_t lcdCs;
    /** @brief LCD data/command GPIO config. */
    vmxDeckHalGpioConfig_t lcdDc;
    /** @brief LCD hardware reset GPIO config. */
    vmxDeckHalGpioConfig_t lcdRst;
    /** @brief LCD SPI + TX DMA config (callback bound at init). */
    vmxDeckHalSpiConfig_t lcdSpi;
    /** @brief Panel orientation as mounted on this board. */
    vmxDeckDisplayOrientation_t lcdOrientation;
    /** @brief Pixel format of the frames flushed to the panel. */
    vmxDeckDisplayPixelFormat_t lcdPixelFormat;
} vmxDeckBoardConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Returns the active board's immutable configuration descriptor.
 * @return Non-NULL pointer to static read-only board configuration.
 */
const vmxDeckBoardConfig_t *vmxDeckBoardGetConfig(void);

/**
 * @brief Binds the device/HAL instances dispatched by hardware interrupt
 *        vectors; must be called before `vmxDeckHalSystemInit()`.
 * @param pTargets Target object pointers (copied internally; may be NULL to
 *                 clear).
 */
void vmxDeckBoardBindIrqTargets(const vmxDeckBoardIrqTargets_t *pTargets);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_firmware */
