/**
 * @file uart.h
 * @brief Portable UART byte-stream HAL interface and opaque factory declaration.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>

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

/** @brief ISR callback signature for received UART byte events. */
typedef void (*vso_hal_uart_rx_byte_fn)(void *ctx, uint8_t byte);

/** @brief ISR callback signature for UART TX-empty (TXE) events. */
typedef void (*vso_hal_uart_tx_empty_fn)(void *ctx);

/** @brief Operations table for a hardware UART peripheral. */
typedef struct vso_hal_uart_ops
{
    bool (*enable_rx_irq)(void *ctx);
    void (*set_tx_irq)(void *ctx, bool enable);
    bool (*transmit_blocking)(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    void (*write_byte_isr)(void *ctx, uint8_t byte);
} vso_hal_uart_ops_t;

/** @brief Bound UART peripheral interface (vtable + backend context pointer). */
typedef struct vso_hal_uart
{
    const vso_hal_uart_ops_t *ops; /**< Operations vtable. */
    void                     *ctx; /**< Concrete HAL instance pointer. */
} vso_hal_uart_t;

/** @brief Caller-owned concrete UART HAL object (interface + opaque storage). */
typedef struct vso_hal_uart_obj
{
    vso_hal_uart_t     iface;                              /**< Bound polymorphic interface. */
    alignas(8) uint8_t storage[VSO_HAL_UART_STORAGE_SIZE]; /**< Backend-private state. */
} vso_hal_uart_obj_t;

/** @brief Portable UART instance identifiers. */
typedef enum vso_uart_id
{
    VSO_UART_1 = 0u,
    VSO_UART_2,
    VSO_UART_6
} vso_uart_id_t;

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

/** @brief Factory initializing @p obj in-place via the active `VSO_HAL_BACKEND`. */
bool vso_hal_uart_create(
    vso_hal_uart_obj_t          *obj,
    const vso_hal_uart_config_t *cfg);

/** @brief Dispatches UART RX/error/TX interrupts for @p obj. */
void vso_hal_uart_irq_handler(vso_hal_uart_obj_t *obj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_hal */
