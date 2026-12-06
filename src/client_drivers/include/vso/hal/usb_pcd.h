/**
 * @file usb_pcd.h
 * @brief Portable USB Peripheral Controller Driver (PCD) abstraction interface.
 *
 * @addtogroup vso_hal_if
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Portable USB endpoint transfer types matching USB 2.0 `bmAttributes` values. */
typedef enum vso_usb_ep_type
{
    VSO_USB_EP_TYPE_CTRL = 0u, /**< Control endpoint (EP0). */
    VSO_USB_EP_TYPE_ISOC = 1u, /**< Isochronous endpoint. */
    VSO_USB_EP_TYPE_BULK = 2u, /**< Bulk data endpoint. */
    VSO_USB_EP_TYPE_INTR = 3u  /**< Interrupt notification endpoint. */
} vso_usb_ep_type_t;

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

/** @brief Bound USB PCD handle (vtable + concrete HAL instance pointer). */
typedef struct vso_hal_usb_pcd
{
    const vso_hal_usb_pcd_ops_t *ops; /**< Operations vtable. */
    void                        *ctx; /**< Concrete HAL USB PCD object passed by pointer. */
} vso_hal_usb_pcd_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal_if */
