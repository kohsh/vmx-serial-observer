/**
 * @file hal_uart.h
 * @brief Opaque-handle STM32 UART HAL interface (zero STM32 headers or defines exposed).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_types.h"

#include <vso/hal/uart.h>

#include <stdalign.h>
#include <stdint.h>

/** @brief Opaque byte storage size for one STM32 UART peripheral instance. */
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

/** @brief Initializes a UART peripheral inside @p storage and returns its opaque handle. */
vso_hal_uart_handle_t *vso_hal_uart_init(
    vso_hal_uart_storage_t      *storage,
    const vso_hal_uart_config_t *cfg);

/** @brief Wraps an opaque UART handle into the portable `vso_hal_uart_t` interface. */
vso_hal_uart_t vso_hal_uart_as_interface(vso_hal_uart_handle_t *handle);

/** @brief Dispatches USART RXNE/error/TXE interrupts for opaque handle @p handle. */
void vso_hal_uart_irq_handler(vso_hal_uart_handle_t *handle);

/** @} */ /* end of vso_stm32_hal */
