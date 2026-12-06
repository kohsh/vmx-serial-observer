/**
 * @file spi.h
 * @brief Portable SPI master TX (polling + optional DMA) abstraction interface.
 *
 * @addtogroup vso_hal_if
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Operations table for an 8-bit SPI master transmitter. */
typedef struct vso_hal_spi_ops
{
    /** @brief Blocking SPI transmit. */
    bool (*transmit)(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    /** @brief Asynchronous DMA SPI transmit (optional; may be NULL if DMA is unavailable). */
    bool (*transmit_dma)(void *ctx, const uint8_t *data, uint16_t len);
} vso_hal_spi_ops_t;

/** @brief Bound SPI bus handle (vtable + concrete HAL instance pointer). */
typedef struct vso_hal_spi
{
    const vso_hal_spi_ops_t *ops; /**< Operations vtable. */
    void                    *ctx; /**< Concrete HAL SPI object passed by pointer. */
} vso_hal_spi_t;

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

/** @} */ /* end of vso_hal_if */
