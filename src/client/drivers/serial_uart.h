/**
 * @file serial_uart.h
 * @brief Interrupt-driven USART1 ring-buffer RX and non-blocking TX driver for FreeRTOS.
 *
 * @defgroup vso_client_drivers STM32F411CE Peripheral Drivers
 * @ingroup vso_client_firmware
 * @brief Thin STM32 HAL drivers isolating hardware peripherals (USART1, SPI1+DMA2 ST7789VW,
 *        TIM3/TIM4 quadrature encoders + PB3/PB8 buttons, TIM2_CH2 PWM backlight) from
 *        portable @ref vso_client_core logic.
 * @{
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

/**
 * @brief Transmits a NUL-terminated debug log string over USART1 (chunked, thread-safe).
 *
 * Uses interrupt-driven TX when FreeRTOS is running, or polling HAL TX during early boot
 * / fault handlers so debug diagnostics always reach the Mini Debugger console.
 */
void vso_serial_uart_write_str(const char *str);

/** @brief USART1 ISR entry point (called by `USART1_IRQHandler` in `stm32f4xx_it.c`). */
void vso_serial_uart_irq_handler(void);

/** @} */ /* end of vso_client_drivers */
