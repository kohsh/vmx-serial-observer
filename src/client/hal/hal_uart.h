/**
 * @file hal_uart.h
 * @brief STM32F4 USART HAL adapter implementing `vso_hal_uart_t` (zero globals).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_rcc_util.h"

#include <vso/hal/uart.h>

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief ISR callback signature for received UART byte events. */
typedef void (*vso_stm32_uart_rx_byte_fn)(void *ctx, uint8_t byte);

/** @brief ISR callback signature for UART TX-empty (TXE) events. */
typedef void (*vso_stm32_uart_tx_empty_fn)(void *ctx);

/** @brief Configuration for an STM32 USART instance. */
typedef struct vso_stm32_uart_config
{
    USART_TypeDef             *instance;    /**< USART peripheral base (e.g. USART1). */
    uint32_t                   baudrate;    /**< Baud rate (e.g. 115200). */
    vso_stm32_af_pin_t         pin_tx;      /**< TX AF pin descriptor. */
    vso_stm32_af_pin_t         pin_rx;      /**< RX AF pin descriptor. */
    IRQn_Type                  irqn;        /**< NVIC IRQ number (e.g. USART1_IRQn). */
    uint32_t                   irq_prio;    /**< NVIC preemption priority. */
    vso_stm32_uart_rx_byte_fn  rx_byte_cb;  /**< ISR callback invoked per RXNE byte. */
    vso_stm32_uart_tx_empty_fn tx_empty_cb; /**< ISR callback invoked on TXE. */
    void                      *cb_ctx;      /**< Context pointer passed to ISR callbacks. */
} vso_stm32_uart_config_t;

/** @brief Concrete STM32 USART instance (lives inside the global object tree). */
typedef struct vso_stm32_uart
{
    UART_HandleTypeDef         huart;
    vso_stm32_uart_rx_byte_fn  rx_byte_cb;
    vso_stm32_uart_tx_empty_fn tx_empty_cb;
    void                      *cb_ctx;
} vso_stm32_uart_t;

/** @brief Enables clocks, configures TX/RX AF pins + NVIC, and initializes UART @p hw. */
bool vso_stm32_uart_init(vso_stm32_uart_t *hw, const vso_stm32_uart_config_t *cfg);

/** @brief Returns a portable `vso_hal_uart_t` interface bound to @p hw. */
vso_hal_uart_t vso_stm32_uart_as_hal(vso_stm32_uart_t *hw);

/** @brief Dispatches USART RXNE/error/TXE interrupts for @p hw. */
void vso_stm32_uart_irq_handler(vso_stm32_uart_t *hw);

/** @} */ /* end of vso_stm32_hal */
