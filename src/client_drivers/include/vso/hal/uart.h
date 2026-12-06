/**
 * @file uart.h
 * @brief Portable UART byte-stream hardware abstraction interface passed by reference.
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

/** @brief Operations table for a hardware UART peripheral. */
typedef struct vso_hal_uart_ops
{
    /** @brief Enables UART RX interrupt reception. */
    bool (*enable_rx_irq)(void *ctx);
    /** @brief Enables or disables UART TX-empty (TXE) interrupt. */
    void (*set_tx_irq)(void *ctx, bool enable);
    /** @brief Blocking polling transmit (used during early boot or fault handlers). */
    bool (*transmit_blocking)(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    /** @brief Writes a single byte directly into the UART TX data register from ISR context. */
    void (*write_byte_isr)(void *ctx, uint8_t byte);
} vso_hal_uart_ops_t;

/** @brief Bound UART peripheral handle (vtable + concrete HAL instance pointer). */
typedef struct vso_hal_uart
{
    const vso_hal_uart_ops_t *ops; /**< Operations vtable. */
    void                     *ctx; /**< Concrete HAL UART object passed by pointer. */
} vso_hal_uart_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal_if */
