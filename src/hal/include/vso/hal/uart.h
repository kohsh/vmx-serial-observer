/**
 * @file uart.h
 * @brief Portable UART byte-stream HAL interface and opaque factory declaration.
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

/** @brief Opaque byte storage size for one concrete platform UART instance. */
#define VSO_HAL_UART_STORAGE_SIZE  (128u)

/** @brief Opaque handle representing an initialized hardware UART peripheral. */
typedef struct vso_hal_uart_handle vso_hal_uart_handle_t;

/** @brief Caller-owned aligned storage for one opaque UART instance. */
typedef struct vso_hal_uart_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_UART_STORAGE_SIZE];
} vso_hal_uart_storage_t;

/** @brief ISR callback signature for received UART byte events. */
typedef void (*vso_hal_uart_rx_byte_fn)(void *ctx, uint8_t byte);

/** @brief ISR callback signature for UART TX-empty (TXE) events. */
typedef void (*vso_hal_uart_tx_empty_fn)(void *ctx);

/** @brief Platform-neutral configuration for a hardware UART peripheral. */
typedef struct vso_hal_uart_config
{
    vso_uart_id_t            uart;
    uint32_t                 baudrate;
    vso_gpio_af_pin_t        pin_tx;
    vso_gpio_af_pin_t        pin_rx;
    uint32_t                 irq_prio;
    vso_hal_uart_rx_byte_fn  rx_byte_cb;
    vso_hal_uart_tx_empty_fn tx_empty_cb;
    void                    *cb_ctx;
} vso_hal_uart_config_t;

/** @brief Operations table for a hardware UART peripheral. */
typedef struct vso_hal_uart_ops
{
    bool (*enable_rx_irq)(void *ctx);
    void (*set_tx_irq)(void *ctx, bool enable);
    bool (*transmit_blocking)(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    void (*write_byte_isr)(void *ctx, uint8_t byte);
} vso_hal_uart_ops_t;

/** @brief Bound UART peripheral interface handle (vtable + backend instance pointer). */
typedef struct vso_hal_uart
{
    const vso_hal_uart_ops_t *ops; /**< Operations vtable. */
    void                     *ctx; /**< Concrete HAL UART handle passed by pointer. */
} vso_hal_uart_t;

/** @brief Factory initializing a UART peripheral inside @p storage via `VSO_HAL_BACKEND`. */
vso_hal_uart_handle_t *vso_hal_uart_create(
    vso_hal_uart_storage_t      *storage,
    const vso_hal_uart_config_t *cfg);

/** @brief Wraps an opaque UART handle into the portable `vso_hal_uart_t` interface. */
vso_hal_uart_t vso_hal_uart_as_interface(vso_hal_uart_handle_t *handle);

/** @brief Dispatches UART RX/error/TX interrupts for opaque handle @p handle. */
void vso_hal_uart_irq_handler(vso_hal_uart_handle_t *handle);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
