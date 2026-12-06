/**
 * @file usb_pcd.h
 * @brief Portable USB Peripheral Controller Driver (PCD) HAL interface and factory.
 *
 * @addtogroup vso_hal
 * @{
 */
#pragma once

#include <vso/hal/types.h>

#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Opaque byte storage size for one concrete platform USB PCD instance. */
#define VSO_HAL_USB_PCD_STORAGE_SIZE  (1536u)

/** @brief Opaque handle representing a configured USB device controller instance. */
typedef struct vso_hal_usb_pcd_handle vso_hal_usb_pcd_handle_t;

/** @brief Caller-owned aligned storage for one opaque USB PCD instance. */
typedef struct vso_hal_usb_pcd_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_USB_PCD_STORAGE_SIZE];
} vso_hal_usb_pcd_storage_t;

/** @brief Portable USB endpoint transfer types matching USB 2.0 `bmAttributes` values. */
typedef enum vso_usb_ep_type
{
    VSO_USB_EP_TYPE_CTRL = 0u, /**< Control endpoint (EP0). */
    VSO_USB_EP_TYPE_ISOC = 1u, /**< Isochronous endpoint. */
    VSO_USB_EP_TYPE_BULK = 2u, /**< Bulk data endpoint. */
    VSO_USB_EP_TYPE_INTR = 3u  /**< Interrupt notification endpoint. */
} vso_usb_ep_type_t;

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

/** @brief Operations table for a USB full-speed device peripheral controller. */
typedef struct vso_hal_usb_pcd_ops
{
    bool     (*is_hw_present)(void *ctx);
    bool     (*start)(void *ctx);
    void     (*set_address)(void *ctx, uint8_t address);
    void     (*ep_open)(void *ctx, uint8_t ep_addr, uint16_t max_pkt, vso_usb_ep_type_t ep_type);
    void     (*ep_close)(void *ctx, uint8_t ep_addr);
    void     (*ep_flush)(void *ctx, uint8_t ep_addr);
    void     (*ep_set_stall)(void *ctx, uint8_t ep_addr);
    void     (*ep_clr_stall)(void *ctx, uint8_t ep_addr);
    bool     (*ep_transmit)(void *ctx, uint8_t ep_addr, const uint8_t *buf, uint32_t len);
    bool     (*ep_receive)(void *ctx, uint8_t ep_addr, uint8_t *buf, uint32_t len);
    uint32_t (*ep_get_rx_count)(void *ctx, uint8_t ep_addr);
    void     (*get_device_uid)(void *ctx, uint32_t uid_out[3]);
} vso_hal_usb_pcd_ops_t;

/** @brief Bound USB PCD interface handle (vtable + backend instance pointer). */
typedef struct vso_hal_usb_pcd
{
    const vso_hal_usb_pcd_ops_t *ops; /**< Operations vtable. */
    void                        *ctx; /**< Concrete HAL USB PCD handle passed by pointer. */
} vso_hal_usb_pcd_t;

/** @brief Factory binding USB controller config inside @p storage via `VSO_HAL_BACKEND`. */
vso_hal_usb_pcd_handle_t *vso_hal_usb_pcd_create(
    vso_hal_usb_pcd_storage_t      *storage,
    const vso_hal_usb_pcd_config_t *cfg);

/** @brief Wraps an opaque USB PCD handle into the portable `vso_hal_usb_pcd_t` interface. */
vso_hal_usb_pcd_t vso_hal_usb_pcd_as_interface(vso_hal_usb_pcd_handle_t *handle);

/** @brief Dispatches the USB controller interrupt for opaque handle @p handle. */
void vso_hal_usb_pcd_irq_handler(vso_hal_usb_pcd_handle_t *handle);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
