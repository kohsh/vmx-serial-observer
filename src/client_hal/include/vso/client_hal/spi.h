/**
 * @file spi.h
 * @brief Portable SPI master TX (polling + optional DMA) HAL interface and factory.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>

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

/** @brief Callback invoked in ISR context when an SPI DMA TX transfer completes. */
typedef void (*vso_hal_spi_tx_cplt_fn)(void *ctx);

/** @brief Operations table for an 8-bit SPI master transmitter. */
typedef struct vso_hal_spi_ops
{
    bool (*transmit)(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    bool (*transmit_dma)(void *ctx, const uint8_t *data, uint16_t len);
} vso_hal_spi_ops_t;

/** @brief Bound SPI bus interface (vtable + backend context pointer). */
typedef struct vso_hal_spi
{
    const vso_hal_spi_ops_t *ops; /**< Operations vtable. */
    void                    *ctx; /**< Concrete HAL instance pointer. */
} vso_hal_spi_t;

/** @brief Caller-owned concrete SPI + TX DMA HAL object (interface + opaque storage). */
typedef struct vso_hal_spi_obj
{
    vso_hal_spi_t      iface;                             /**< Bound polymorphic interface. */
    alignas(8) uint8_t storage[VSO_HAL_SPI_STORAGE_SIZE]; /**< Backend-private state. */
} vso_hal_spi_obj_t;

/** @brief Portable SPI bus instance identifiers. */
typedef enum vso_spi_id
{
    VSO_SPI_1 = 0u,
    VSO_SPI_2,
    VSO_SPI_3
} vso_spi_id_t;

/** @brief Portable SPI clock divider prescaler options. */
typedef enum vso_spi_prescaler
{
    VSO_SPI_PRESCALER_2 = 0u,
    VSO_SPI_PRESCALER_4,
    VSO_SPI_PRESCALER_8,
    VSO_SPI_PRESCALER_16,
    VSO_SPI_PRESCALER_32,
    VSO_SPI_PRESCALER_64,
    VSO_SPI_PRESCALER_128,
    VSO_SPI_PRESCALER_256
} vso_spi_prescaler_t;

/** @brief Portable SPI DMA stream binding descriptor (`enabled == false` disables DMA). */
typedef struct vso_spi_dma_config
{
    bool     enabled;
    uint8_t  controller; /**< DMA controller number (e.g. 1 or 2). */
    uint8_t  stream;     /**< Stream index (0..7). */
    uint8_t  channel;    /**< Channel selection (0..7). */
    uint32_t irq_prio;   /**< Interrupt preemption priority. */
} vso_spi_dma_config_t;

/** @brief Platform-neutral configuration for an SPI master + optional TX DMA stream. */
typedef struct vso_hal_spi_config
{
    vso_spi_id_t           spi;
    vso_spi_prescaler_t    prescaler;
    vso_gpio_af_pin_t      pin_sck;
    vso_gpio_af_pin_t      pin_mosi;
    vso_spi_dma_config_t   dma_tx;
    vso_hal_spi_tx_cplt_fn tx_cplt_cb;
    void                  *tx_cplt_ctx;
} vso_hal_spi_config_t;

/** @brief Factory initializing @p obj in-place via the active `VSO_HAL_BACKEND`. */
bool vso_hal_spi_create(
    vso_hal_spi_obj_t          *obj,
    const vso_hal_spi_config_t *cfg);

/** @brief Dispatches the TX DMA stream interrupt for @p obj. */
void vso_hal_spi_dma_tx_irq_handler(vso_hal_spi_obj_t *obj);

/** @brief Dispatches the SPI peripheral interrupt for @p obj. */
void vso_hal_spi_irq_handler(vso_hal_spi_obj_t *obj);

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

/** @} */ /* end of vso_client_hal */
