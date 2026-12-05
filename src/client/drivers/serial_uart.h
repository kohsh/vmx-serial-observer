/**
 * @file serial_uart.h
 * @brief Interrupt-driven USART1 ring-buffer RX and non-blocking TX driver for FreeRTOS.
 */
#pragma once

#include <stm32f4xx_hal.h>
#include <FreeRTOS.h>
#include <task.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Global HAL handle for USART1 (referenced by `stm32f4xx_it.c`). */
extern UART_HandleTypeDef g_vsoUart;

/**
 * @brief Initializes USART1 (PA9 TX / PA10 RX, 115200 8N1) and RXNE ring buffer.
 * @param rx_notify_task FreeRTOS task handle notified on frame delimiters (may be set later).
 * @return true on success.
 */
bool vso_serial_uart_init(TaskHandle_t rx_notify_task);

/** @brief Registers or updates the FreeRTOS task notified when RX data arrives. */
void vso_serial_uart_set_rx_task(TaskHandle_t rx_notify_task);

/**
 * @brief Reads up to @p max_len bytes from the lock-free RX ring buffer.
 * @return Number of bytes copied into @p dst.
 */
size_t vso_serial_uart_read(uint8_t *dst, size_t max_len);

/**
 * @brief Transmits a complete wire frame over USART1 (blocks caller via FreeRTOS semaphore).
 * @return true if the entire buffer was transmitted.
 */
bool vso_serial_uart_write(const uint8_t *data, size_t len);

/** @brief USART1 ISR entry point (called by `USART1_IRQHandler` in `stm32f4xx_it.c`). */
void vso_serial_uart_irq_handler(void);
