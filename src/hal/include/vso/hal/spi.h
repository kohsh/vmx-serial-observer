/**
 * @file spi.h
 * @brief Portable SPI master TX (polling + optional DMA) HAL interface and factory.
 *
 * @addtogroup vso_hal
 * @{
 */
#pragma once

#include <vso/hal/types.h>

#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Opaque byte storage size for one concrete platform SPI + TX DMA instance. */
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

/** @brief Operations table for an 8-bit SPI master transmitter. */
typedef struct vso_hal_spi_ops
{
    bool (*transmit)(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    bool (*transmit_dma)(void *ctx, const uint8_t *data, uint16_t len);
} vso_hal_spi_ops_t;

/** @brief Bound SPI bus interface handle (vtable + backend instance pointer). */
typedef struct vso_hal_spi
{
    const vso_hal_spi_ops_t *ops; /**< Operations vtable. */
    void                    *ctx; /**< Concrete HAL SPI handle passed by pointer. */
} vso_hal_spi_t;

/** @brief Factory initializing SPI + optional TX DMA inside @p storage via `VSO_HAL_BACKEND`. */
vso_hal_spi_handle_t *vso_hal_spi_create(
    vso_hal_spi_storage_t      *storage,
    const vso_hal_spi_config_t *cfg);

/** @brief Wraps an opaque SPI handle into the portable `vso_hal_spi_t` interface. */
vso_hal_spi_t vso_hal_spi_as_interface(vso_hal_spi_handle_t *handle);

/** @brief Dispatches the TX DMA stream interrupt for opaque handle @p handle. */
void vso_hal_spi_dma_tx_irq_handler(vso_hal_spi_handle_t *handle);

/** @brief Dispatches the SPI peripheral interrupt for opaque handle @p handle. */
void vso_hal_spi_irq_handler(vso_hal_spi_handle_t *handle);

/** @brief Performs a blocking SPI transmit on a bound SPI bus. */
static inline bool vso_hal_spi_transmit(
    const vso_hal_spi_t *spi,
    const uint8_t       *data,
    uint16_t             len,
    uint32_t             timeout_ms)
{
    if (spi != NULL && spi->ops != NULL && spi->ops->transmit != NULL)
    {
        return spi->ops->transmit(spi->ctx, data, len, timeout_ms);
    }
    return false;
}

/** @brief Starts an asynchronous DMA SPI transmit (returns false if unavailable or busy). */
static inline bool vso_hal_spi_transmit_dma(
    const vso_hal_spi_t *spi,
    const uint8_t       *data,
    uint16_t             len)
{
    if (spi != NULL && spi->ops != NULL && spi->ops->transmit_dma != NULL)
    {
        return spi->ops->transmit_dma(spi->ctx, data, len);
    }
    return false;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
