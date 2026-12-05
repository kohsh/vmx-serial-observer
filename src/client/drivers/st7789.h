/**
 * @file st7789.h
 * @brief GMT020-02 (ST7789VW, 320x240 landscape) SPI1 + DMA2 display driver with LVGL-ready flush API.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Global HAL handles for SPI1 and its TX DMA stream (referenced by `stm32f4xx_it.c`). */
extern SPI_HandleTypeDef g_vsoSpi;
extern DMA_HandleTypeDef g_vsoSpiTxDma;

/** @brief Initializes SPI1, DMA2 Stream 3, control GPIOs, and runs the ST7789VW init sequence. */
bool vso_st7789_init(void);

/**
 * @brief Asynchronously flushes an RGB565 pixel rectangle over SPI1 DMA (LVGL-compatible boundary).
 *
 * Waits for any in-flight DMA strip transfer before starting the new rectangle, then
 * launches DMA2 and returns immediately so the CPU can render the next ping-pong strip.
 *
 * @note Byte-swaps @p pixels in-place into big-endian SPI wire order using Cortex-M4 `__REV16`.
 */
void vso_st7789_flush_rect(
    uint16_t  x0,
    uint16_t  y0,
    uint16_t  x1,
    uint16_t  y1,
    uint16_t *pixels);

/** @brief Blocks until any in-flight SPI DMA transfer has completed and CS is released. */
void vso_st7789_wait_idle(void);

/** @brief Callback invoked by `HAL_SPI_TxCpltCallback` when a DMA strip completes. */
void vso_st7789_on_tx_cplt_isr(void);

/** @} */ /* end of vso_client_drivers */
