/**
 * @file board.h
 * @brief Target-independent Board Support Package (BSP) configuration contract.
 *
 * Each concrete board package under `src/client/boards/<VSO_BOARD>/` implements
 * `vsoBoardGetConfig()` and `vsoBoardBindIrqTargets()` (alongside its
 * board-specific interrupt vectors), keeping `main.c`, `system_context.c`, and
 * `tasks/task_*.c` 100% portable across MCUs and board revisions from different
 * vendors.
 *
 * @defgroup vso_client_firmware Embedded Client Firmware
 * @brief Board-agnostic embedded application built around a single global
 *        object tree (`vsoSystem_t gVsoSystem`), factory-backed
 *        @ref vso_client_hal and @ref vso_client_os libraries, standalone C11
 *        drivers, pluggable BSPs (`src/client/boards/<VSO_BOARD>/`), and
 *        dedicated per-task translation units (`task_*.c`).
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vso/client_hal/gpio.h>
#include <vso/client_hal/pwm.h>
#include <vso/client_hal/quad_timer.h>
#include <vso/client_hal/spi.h>
#include <vso/client_hal/system.h>
#include <vso/client_hal/timebase.h>
#include <vso/client_hal/uart.h>
#include <vso/client_hal/usb_pcd.h>
#include <vso/drivers/display_types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

struct vsoSerialUartDev;
struct vsoSerialUsbDev;
struct vsoSt7789Dev;

/**
 * @brief Device/HAL object pointers bound at boot so BSP interrupt handlers can
 *        dispatch hardware IRQs without coupling `vso::board` to `system_context.h`
 *        or `vso::client_core`.
 */
typedef struct vsoBoardIrqTargets
{
    /** @brief System 1 kHz HAL timebase instance. */
    vsoHalTimebaseObj_t *pTimebase;
    /** @brief Debug/Renode UART serial driver instance. */
    struct vsoSerialUartDev *pSerialUart;
    /** @brief ST7789VW SPI+DMA display driver instance. */
    struct vsoSt7789Dev *pDisplay;
    /** @brief USB CDC-ACM virtual COM port driver instance. */
    struct vsoSerialUsbDev *pSerialUsb;
} vsoBoardIrqTargets_t;

/**
 * @brief Complete immutable board hardware descriptor supplied by the active
 *        `VSO_BOARD`.
 */
typedef struct vsoBoardConfig
{
    /** @brief Short board name for UI diagnostics. */
    const char *pName;
    /** @brief Boot log banner string. */
    const char *pBootBanner;
    /** @brief Human-readable debug UART label. */
    const char *pDebugUartLabel;

    /** @brief System oscillator/PLL/bus clock config. */
    vsoHalClockConfig_t clock;
    /** @brief Dedicated HAL 1 kHz tick timer config. */
    vsoHalTimebaseConfig_t timebase;

    /** @brief Status LED GPIO config. */
    vsoHalGpioConfig_t ledGpio;
    /** @brief True if LOW illuminates status LED. */
    bool bLedActiveLow;

    /** @brief UART hardware config (callbacks bound at init). */
    vsoHalUartConfig_t uart;

    /** @brief Navigation encoder quadrature timer config. */
    vsoHalQuadTimerConfig_t encNavTimer;
    /** @brief Navigation encoder pushbutton GPIO config. */
    vsoHalGpioConfig_t encNavButton;
    /** @brief True for active-low navigation switch. */
    bool bEncNavActiveLow;

    /** @brief Volume encoder quadrature timer config. */
    vsoHalQuadTimerConfig_t encVolTimer;
    /** @brief Volume encoder pushbutton GPIO config. */
    vsoHalGpioConfig_t encVolButton;
    /** @brief True for active-low volume switch. */
    bool bEncVolActiveLow;

    /** @brief USB PCD hardware config (callbacks bound at init). */
    vsoHalUsbPcdConfig_t usbPcd;
    /** @brief USB Vendor ID (`idVendor`). */
    uint16_t usbVid;
    /** @brief USB Product ID (`idProduct`). */
    uint16_t usbPid;
    /** @brief USB iManufacturer descriptor string. */
    const char *pUsbManufacturer;
    /** @brief USB iProduct descriptor string. */
    const char *pUsbProduct;
    /** @brief Prefix prepended to MCU UID serial string. */
    const char *pUsbSerialPrefix;

    /** @brief Backlight PWM timer & pin config. */
    vsoHalPwmConfig_t backlightPwm;
    /** @brief PWM compare value for 100% brightness. */
    uint32_t backlightMaxCmp;
    /** @brief True if inverted PWM polarity. */
    bool bBacklightActiveLow;

    /** @brief LCD chip-select GPIO config. */
    vsoHalGpioConfig_t lcdCs;
    /** @brief LCD data/command GPIO config. */
    vsoHalGpioConfig_t lcdDc;
    /** @brief LCD hardware reset GPIO config. */
    vsoHalGpioConfig_t lcdRst;
    /** @brief LCD SPI + TX DMA config (callback bound at init). */
    vsoHalSpiConfig_t lcdSpi;
    /** @brief Panel orientation as mounted on this board. */
    vsoDisplayOrientation_t lcdOrientation;
    /** @brief Pixel format of the frames flushed to the panel. */
    vsoDisplayPixelFormat_t lcdPixelFormat;
} vsoBoardConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Returns the active board's immutable configuration descriptor.
 * @return Non-NULL pointer to static read-only board configuration.
 */
const vsoBoardConfig_t *vsoBoardGetConfig(void);

/**
 * @brief Binds the device/HAL instances dispatched by hardware interrupt
 *        vectors; must be called before `vsoHalSystemInit()`.
 * @param pTargets Target object pointers (copied internally; may be NULL to
 *                 clear).
 */
void vsoBoardBindIrqTargets(const vsoBoardIrqTargets_t *pTargets);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_firmware */
