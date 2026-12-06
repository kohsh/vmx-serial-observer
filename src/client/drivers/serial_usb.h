/**
 * @file serial_usb.h
 * @brief Native STM32F411CE USB OTG FS CDC-ACM (Virtual COM Port) driver.
 *
 * Exposes the Black Pill's built-in USB-C connector (`PA11`/`PA12`) as a
 * driverless USB 2.0 Full-Speed CDC-ACM serial port on Windows 10/11
 * (`usbser.sys`), macOS (`AppleUSBCDC`), and Linux (`cdc_acm`), using unique
 * `"VMX Serial Observer"` / `"VSO Audio Controller"` / `"VSO-<UID>"` USB
 * descriptors for zero-configuration host auto-detection.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <FreeRTOS.h>
#include <stm32f4xx_hal.h>
#include <task.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Global HAL PCD handle for OTG_FS (referenced by `OTG_FS_IRQHandler`). */
extern PCD_HandleTypeDef g_vsoPcd;

/** @name USB CDC Lifecycle Event Flags
 * Bitmask flags returned by `vso_serial_usb_take_events()`.
 * @{ */
#define VSO_USB_EVENT_CONFIGURED    ((uint32_t)(1u << 0)) /**< Host completed USB SetConfiguration(1). */
#define VSO_USB_EVENT_DISCONNECTED  ((uint32_t)(1u << 1)) /**< USB reset, unconfigured, suspended, or unplugged. */
#define VSO_USB_EVENT_DTR_ASSERTED  ((uint32_t)(1u << 2)) /**< Host asserted CDC DTR (opened Virtual COM Port). */
#define VSO_USB_EVENT_DTR_DROPPED   ((uint32_t)(1u << 3)) /**< Host deasserted CDC DTR (closed port or terminated). */
/** @} */

/**
 * @brief Initializes USB OTG FS in Device CDC-ACM mode and attaches pull-up.
 *
 * Detects whether the OTG_FS hardware core is present (`USB_OTG_FS->CID != 0`);
 * returns `false` immediately on emulators without USB silicon (such as Renode).
 *
 * @param rx_notify_task FreeRTOS task handle notified on incoming USB RX frames and lifecycle events.
 * @return `true` if USB OTG FS started cleanly.
 */
bool vso_serial_usb_init(TaskHandle_t rx_notify_task);

/** @brief Updates the FreeRTOS task handle notified upon incoming USB CDC RX bytes or link events. */
void vso_serial_usb_set_rx_task(TaskHandle_t rx_notify_task);

/** @brief Returns `true` when running on real STM32F411CE USB OTG FS hardware (false on Renode). */
bool vso_serial_usb_is_present(void);

/** @brief Returns `true` once the USB host has enumerated and configured the CDC interface. */
bool vso_serial_usb_is_ready(void);

/** @brief Returns `true` when the host has both configured the CDC interface and asserted DTR. */
bool vso_serial_usb_is_dtr_active(void);

/**
 * @brief Atomically reads and clears latched `VSO_USB_EVENT_*` lifecycle flags.
 * @return Bitmask of USB lifecycle transitions observed since the previous call.
 */
uint32_t vso_serial_usb_take_events(void);

/**
 * @brief Non-blocking read of up to @p max_len bytes from the USB CDC RX ring buffer.
 *
 * @param dst     Destination buffer.
 * @param max_len Maximum number of bytes to read.
 * @return Number of bytes copied into @p dst.
 */
size_t vso_serial_usb_read(uint8_t *dst, size_t max_len);

/**
 * @brief Thread-safe blocking USB Bulk IN write of one encoded COBS frame.
 *
 * Handles full-speed 64-byte ZLP termination automatically and times out cleanly
 * if no host application is currently draining the Virtual COM Port.
 *
 * @param data Bytes to transmit.
 * @param len  Number of bytes (`1..VSO_MAX_ENCODED_FRAME_SIZE`).
 * @return `true` if transmitted cleanly, `false` if USB is not ready or timed out.
 */
bool vso_serial_usb_write(const uint8_t *data, size_t len);

/** @} */ /* end of vso_client_drivers */
