/**
 * @file task_display.h
 * @ingroup vso_client_firmware
 * @brief FreeRTOS `DisplayTask` entry point (receives `vso_system_t *` via `pvParameters`).
 */
#pragma once

/**
 * @brief Owns backlight and ST7789VW display rendering, drains input queue, advances peak
 *        ballistics, and flushes dirty 24 px RGB565 ping-pong strips over SPI DMA.
 * @param pvParameters Pointer to the root `vso_system_t` object tree.
 */
void vso_task_display(void *pvParameters);
