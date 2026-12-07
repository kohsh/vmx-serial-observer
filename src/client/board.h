/**
 * @file board.h
 * @brief Target-independent Board Support Package (BSP) configuration contract.
 *
 * Each concrete board package under `src/client/boards/<VSO_BOARD>/` implements
 * `vso_board_get_config()` (plus its board-specific interrupt vectors and timebase
 * hook), keeping `main.c`, `system_context.c`, and `tasks/task_*.c` 100% portable
 * across MCUs and board revisions from different vendors.
 *
 * @defgroup vso_client_firmware Embedded Client Firmware
 * @brief Board-agnostic embedded application built around a single global object tree
 *        (`vso_system_t g_vso_system`), factory-backed @ref vso_client_hal and @ref vso_client_os
 *        libraries, standalone C11 drivers, pluggable BSPs (`src/client/boards/<VSO_BOARD>/`),
 *        and dedicated per-task translation units (`task_*.c`).
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>
#include <vso/client_hal/pwm.h>
#include <vso/client_hal/quad_timer.h>
#include <vso/client_hal/spi.h>
#include <vso/client_hal/system.h>
#include <vso/client_hal/uart.h>
#include <vso/client_hal/usb_pcd.h>

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Complete immutable board hardware descriptor supplied by the active `VSO_BOARD`. */
typedef struct vso_board_config
{
    const char                 *name;                 /**< Short board name for UI diagnostics. */
    const char                 *boot_banner;          /**< Boot log banner string. */
    const char                 *debug_uart_label;     /**< Human-readable debug UART label. */

    vso_hal_clock_config_t      clock;                /**< System oscillator/PLL/bus clock config. */

    vso_hal_gpio_config_t       led_gpio;             /**< Status LED GPIO config. */
    bool                        led_active_low;       /**< True if LOW illuminates status LED. */

    vso_hal_uart_config_t       uart;                 /**< UART hardware config (callbacks bound at init). */

    vso_hal_quad_timer_config_t enc_nav_timer;        /**< Navigation encoder quadrature timer config. */
    vso_hal_gpio_config_t       enc_nav_button;       /**< Navigation encoder pushbutton GPIO config. */
    bool                        enc_nav_active_low;   /**< True for active-low navigation switch. */

    vso_hal_quad_timer_config_t enc_vol_timer;        /**< Volume encoder quadrature timer config. */
    vso_hal_gpio_config_t       enc_vol_button;       /**< Volume encoder pushbutton GPIO config. */
    bool                        enc_vol_active_low;   /**< True for active-low volume switch. */

    vso_hal_usb_pcd_config_t    usb_pcd;              /**< USB PCD hardware config (callbacks bound at init). */
    uint16_t                    usb_vid;              /**< USB Vendor ID (`idVendor`). */
    uint16_t                    usb_pid;              /**< USB Product ID (`idProduct`). */
    const char                 *usb_manufacturer;     /**< USB iManufacturer descriptor string. */
    const char                 *usb_product;          /**< USB iProduct descriptor string. */
    const char                 *usb_serial_prefix;    /**< Prefix prepended to MCU UID serial string. */

    vso_hal_pwm_config_t        backlight_pwm;        /**< Backlight PWM timer & pin config. */
    uint32_t                    backlight_max_cmp;    /**< PWM compare value for 100% brightness. */
    bool                        backlight_active_low; /**< True if inverted PWM polarity. */

    vso_hal_gpio_config_t       lcd_cs;               /**< LCD chip-select GPIO config. */
    vso_hal_gpio_config_t       lcd_dc;               /**< LCD data/command GPIO config. */
    vso_hal_gpio_config_t       lcd_rst;              /**< LCD hardware reset GPIO config. */
    vso_hal_spi_config_t        lcd_spi;              /**< LCD SPI + TX DMA config (callback bound at init). */
    uint8_t                     lcd_madctl;           /**< Panel MADCTL orientation register value. */
    uint8_t                     lcd_colmod;           /**< Panel COLMOD pixel-format register value. */
} vso_board_config_t;

/**
 * @brief Returns the active board's immutable configuration descriptor.
 * @return Non-NULL pointer to static read-only board configuration.
 */
const vso_board_config_t *vso_board_get_config(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_firmware */
