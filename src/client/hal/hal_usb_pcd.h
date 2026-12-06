/**
 * @file hal_usb_pcd.h
 * @brief Opaque-handle STM32 USB OTG FS PCD HAL interface (zero STM32 headers exposed).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_types.h"

#include <vso/hal/usb_pcd.h>

#include <stdalign.h>
#include <stdint.h>

/** @brief Opaque byte storage size for one STM32 USB OTG FS PCD instance. */
#define VSO_HAL_USB_PCD_STORAGE_SIZE  (1536u)

/** @brief Opaque handle representing a configured USB device controller instance. */
typedef struct vso_hal_usb_pcd_handle vso_hal_usb_pcd_handle_t;

/** @brief Caller-owned aligned storage for one opaque USB PCD instance. */
typedef struct vso_hal_usb_pcd_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_USB_PCD_STORAGE_SIZE];
} vso_hal_usb_pcd_storage_t;

/** @brief Event callback table dispatched from USB controller ISR context. */
typedef struct vso_hal_usb_pcd_callbacks
{
    void (*on_reset)(void *ctx);
    void (*on_disconnect)(void *ctx);
    void (*on_suspend)(void *ctx);
    void (*on_setup)(void *ctx, const uint8_t setup[8]);
    void (*on_data_in)(void *ctx, uint8_t epnum);
    void (*on_data_out)(void *ctx, uint8_t epnum);
} vso_hal_usb_pcd_callbacks_t;

/** @brief Platform-neutral configuration for a USB device controller instance. */
typedef struct vso_hal_usb_pcd_config
{
    vso_usb_id_t                       usb;
    vso_gpio_af_pin_t                  pin_dm;
    vso_gpio_af_pin_t                  pin_dp;
    uint32_t                           irq_prio;
    const vso_hal_usb_pcd_callbacks_t *callbacks;
    void                              *cb_ctx;
} vso_hal_usb_pcd_config_t;

/** @brief Binds USB controller configuration inside @p storage and returns its opaque handle. */
vso_hal_usb_pcd_handle_t *vso_hal_usb_pcd_init(
    vso_hal_usb_pcd_storage_t      *storage,
    const vso_hal_usb_pcd_config_t *cfg);

/** @brief Wraps an opaque USB PCD handle into the portable `vso_hal_usb_pcd_t` interface. */
vso_hal_usb_pcd_t vso_hal_usb_pcd_as_interface(vso_hal_usb_pcd_handle_t *handle);

/** @brief Dispatches the USB controller interrupt for opaque handle @p handle. */
void vso_hal_usb_pcd_irq_handler(vso_hal_usb_pcd_handle_t *handle);

/** @} */ /* end of vso_stm32_hal */
