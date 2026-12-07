/**
 * @file task_display.h
 * @ingroup vso_client_firmware
 * @brief OS `DisplayTask` entry point (receives `vsoSystem_t *` via `pArg`).
 */
#pragma once

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Owns backlight and ST7789VW display rendering, drains input queue,
 *        advances peak ballistics, and flushes dirty 24 px RGB565 ping-pong
 *        strips over SPI DMA.
 * @param pArg Pointer to the root `vsoSystem_t` object tree.
 */
void vsoTaskDisplay(void *pArg);
