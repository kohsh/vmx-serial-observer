/**
 * @file hal_spi.h
 * @brief Opaque-handle STM32 SPI master + DMA HAL interface (zero STM32 headers exposed).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_types.h"

#include <vso/hal/spi.h>

#include <stdalign.h>
#include <stdint.h>

/** @brief Opaque byte storage size for one STM32 SPI + TX DMA instance. */
#define VSO_HAL_SPI_STORAGE_SIZE  (256u)

/** @brief Opaque handle representing an initialized SPI master + TX DMA peripheral. */
typedef struct vso_hal_spi_handle vso_hal_spi_handle_t;

/** @brief Caller-owned aligned storage for one opaque SPI instance. */
typedef struct vso_hal_spi_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_SPI_STORAGE_SIZE];
} vso_hal_spi_storage_t;

/** @brief Callback invoked in ISR context when an SPI DMA TX transfer completes. */
typedef void (*vso_hal_spi_tx_cplt_fn)(void *ctx);

/** @brief Platform-neutral configuration for an SPI master + optional TX DMA stream. */
typedef struct vso_hal_spi_config
{
    vso_spi_id_t            spi;
    vso_spi_prescaler_t     prescaler;
    vso_gpio_af_pin_t       pin_sck;
    vso_gpio_af_pin_t       pin_mosi;
    vso_dma_stream_config_t dma_tx;
    vso_hal_spi_tx_cplt_fn  tx_cplt_cb;
    void                   *tx_cplt_ctx;
} vso_hal_spi_config_t;

/** @brief Initializes SPI + optional TX DMA inside @p storage and returns its opaque handle. */
vso_hal_spi_handle_t *vso_hal_spi_init(
    vso_hal_spi_storage_t      *storage,
    const vso_hal_spi_config_t *cfg);

/** @brief Wraps an opaque SPI handle into the portable `vso_hal_spi_t` interface. */
vso_hal_spi_t vso_hal_spi_as_interface(vso_hal_spi_handle_t *handle);

/** @brief Dispatches the TX DMA stream interrupt for opaque handle @p handle. */
void vso_hal_spi_dma_tx_irq_handler(vso_hal_spi_handle_t *handle);

/** @brief Dispatches the SPI peripheral interrupt for opaque handle @p handle. */
void vso_hal_spi_irq_handler(vso_hal_spi_handle_t *handle);

/** @} */ /* end of vso_stm32_hal */
