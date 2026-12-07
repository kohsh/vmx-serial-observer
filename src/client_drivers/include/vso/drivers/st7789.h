/**
 * @file st7789.h
 * @brief Portable ST7789VW 320x240 SPI+DMA display driver with LVGL-ready flush API.
 *
 * Decoupled from MCU peripherals via @ref vso_client_hal and OS synchronization via @ref vso_client_os.
 * All hardware handles (SPI, CS, DC, RST) and the optional DMA completion semaphore are
 * injected into `vso_st7789_dev_t` at initialization time.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>
#include <vso/client_hal/spi.h>
#include <vso/client_os/os.h>

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Default ST7789VW MADCTL for horizontal 320x240 landscape (MY | MV, RGB). */
#define VSO_ST7789_MADCTL_LANDSCAPE  (0xA0u)

/** @brief Default ST7789VW COLMOD for 16-bit RGB565 pixels. */
#define VSO_ST7789_COLMOD_RGB565     (0x55u)

/** @brief Configuration passed to `vso_st7789_init()`. */
typedef struct vso_st7789_config
{
    const vso_hal_spi_config_t  *spi_cfg;      /**< Hardware SPI + DMA config (used when `spi.ops == NULL`). */
    const vso_hal_gpio_config_t *cs_cfg;       /**< Hardware CS GPIO config (used when `cs.ops == NULL`). */
    const vso_hal_gpio_config_t *dc_cfg;       /**< Hardware DC GPIO config (used when `dc.ops == NULL`). */
    const vso_hal_gpio_config_t *rst_cfg;      /**< Hardware RST GPIO config (used when `rst.ops == NULL`). */
    vso_hal_spi_t                spi;          /**< Optional pre-bound SPI interface (for host mocks). */
    vso_hal_gpio_t               cs;           /**< Optional pre-bound CS GPIO interface (for host mocks). */
    vso_hal_gpio_t               dc;           /**< Optional pre-bound DC GPIO interface (for host mocks). */
    vso_hal_gpio_t               rst;          /**< Optional pre-bound RST GPIO interface (for host mocks). */
    vso_os_t                     os;           /**< OS delay and semaphore operations. */
    vso_os_sem_t                *dma_done_sem; /**< Optional pre-created binary semaphore (NULL -> created via OS). */
    uint8_t                      madctl;       /**< MADCTL register value (0 -> VSO_ST7789_MADCTL_LANDSCAPE). */
    uint8_t                      colmod;       /**< COLMOD register value (0 -> VSO_ST7789_COLMOD_RGB565). */
} vso_st7789_config_t;

/** @brief Per-instance ST7789VW display device owning its SPI + GPIO HAL objects. */
typedef struct vso_st7789_dev
{
    vso_hal_spi_obj_t  spi;          /**< Owned SPI + TX DMA HAL object. */
    vso_hal_gpio_obj_t cs;           /**< Owned chip-select GPIO HAL object. */
    vso_hal_gpio_obj_t dc;           /**< Owned data/command GPIO HAL object. */
    vso_hal_gpio_obj_t rst;          /**< Owned reset GPIO HAL object. */
    vso_os_t           os;
    vso_os_sem_t      *dma_done_sem;
    uint8_t            madctl;
    uint8_t            colmod;
    volatile bool      dma_busy;
    bool               initialized;
} vso_st7789_dev_t;

/**
 * @brief Initializes an ST7789VW display instance and executes the panel startup sequence.
 * @param dev Display device instance pointer.
 * @param cfg Hardware/OS bindings and panel orientation/color-mode configuration.
 * @return true on success.
 */
bool vso_st7789_init(vso_st7789_dev_t *dev, const vso_st7789_config_t *cfg);

/**
 * @brief Asynchronously flushes an RGB565 pixel rectangle over SPI DMA (LVGL-compatible boundary).
 *
 * Waits for any in-flight DMA strip transfer before starting the new rectangle, then
 * launches SPI DMA and returns immediately so the CPU can render the next ping-pong strip.
 *
 * @note Byte-swaps @p pixels in-place into big-endian SPI wire order.
 */
void vso_st7789_flush_rect(
    vso_st7789_dev_t *dev,
    uint16_t          x0,
    uint16_t          y0,
    uint16_t          x1,
    uint16_t          y1,
    uint16_t         *pixels);

/** @brief Blocks until any in-flight SPI DMA transfer has completed and CS is released. */
void vso_st7789_wait_idle(vso_st7789_dev_t *dev);

/** @brief Callback invoked from SPI DMA TX-complete ISR for the given display instance. */
void vso_st7789_on_tx_cplt_isr(vso_st7789_dev_t *dev);

/** @brief Dispatches the owned SPI peripheral interrupt for @p dev. */
void vso_st7789_spi_irq_handler(vso_st7789_dev_t *dev);

/** @brief Dispatches the owned SPI TX DMA interrupt for @p dev. */
void vso_st7789_dma_tx_irq_handler(vso_st7789_dev_t *dev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
