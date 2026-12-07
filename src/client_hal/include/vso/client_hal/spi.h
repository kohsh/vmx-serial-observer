/**
 * @file spi.h
 * @brief Portable SPI master TX (polling + optional DMA) HAL interface and
 *        factory.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vso/client_hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform SPI + TX DMA
 *        instance.
 */
#define VSO_HAL_SPI_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/**
 * @brief Callback invoked in ISR context when an SPI DMA TX transfer completes.
 */
typedef void (*vsoHalSpiTxCpltFn_t)(void *pCtx);

/** @brief Operations table for an 8-bit SPI master transmitter. */
typedef struct vsoHalSpiOps
{
    bool (*transmit)(void *pCtx, const uint8_t *pData, uint16_t len,
                     uint32_t timeoutMs);
    bool (*transmitDma)(void *pCtx, const uint8_t *pData, uint16_t len);
} vsoHalSpiOps_t;

/** @brief Bound SPI bus interface (vtable + backend context pointer). */
typedef struct vsoHalSpi
{
    /** Operations vtable. */
    const vsoHalSpiOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vsoHalSpi_t;

/**
 * @brief Caller-owned concrete SPI + TX DMA HAL object
 *        (interface + opaque storage).
 */
typedef struct vsoHalSpiObj
{
    /** Bound polymorphic interface. */
    vsoHalSpi_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VSO_HAL_SPI_STORAGE_SIZE];
} vsoHalSpiObj_t;

/** @brief Portable SPI bus instance identifiers. */
typedef enum vsoSpiId
{
    VSO_SPI_1 = 0U,
    VSO_SPI_2,
    VSO_SPI_3,
} vsoSpiId_t;

/** @brief Portable SPI clock divider prescaler options. */
typedef enum vsoSpiPrescaler
{
    VSO_SPI_PRESCALER_2 = 0U,
    VSO_SPI_PRESCALER_4,
    VSO_SPI_PRESCALER_8,
    VSO_SPI_PRESCALER_16,
    VSO_SPI_PRESCALER_32,
    VSO_SPI_PRESCALER_64,
    VSO_SPI_PRESCALER_128,
    VSO_SPI_PRESCALER_256,
} vsoSpiPrescaler_t;

/**
 * @brief Portable SPI DMA stream binding descriptor
 *        (`bEnabled == false` disables DMA).
 */
typedef struct vsoSpiDmaConfig
{
    bool bEnabled;
    /** DMA controller number (e.g. 1 or 2). */
    uint8_t controller;
    /** Stream index (0..7). */
    uint8_t stream;
    /** Channel selection (0..7). */
    uint8_t channel;
    /** Interrupt preemption priority. */
    uint32_t irqPrio;
} vsoSpiDmaConfig_t;

/**
 * @brief Platform-neutral configuration for an SPI master + optional TX DMA
 *        stream.
 */
typedef struct vsoHalSpiConfig
{
    vsoSpiId_t          spi;
    vsoSpiPrescaler_t   prescaler;
    vsoGpioAfPin_t      pinSck;
    vsoGpioAfPin_t      pinMosi;
    vsoSpiDmaConfig_t   dmaTx;
    vsoHalSpiTxCpltFn_t txCpltCb;
    void               *pTxCpltCtx;
} vsoHalSpiConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VSO_HAL_BACKEND`.
 */
bool vsoHalSpiCreate(vsoHalSpiObj_t *pObj, const vsoHalSpiConfig_t *pCfg);

/** @brief Dispatches the TX DMA stream interrupt for @p pObj. */
void vsoHalSpiDmaTxIrqHandler(vsoHalSpiObj_t *pObj);

/** @brief Dispatches the SPI peripheral interrupt for @p pObj. */
void vsoHalSpiIrqHandler(vsoHalSpiObj_t *pObj);

/** @brief Performs a blocking SPI transmit on a bound SPI bus. */
static inline bool vsoHalSpiTransmit(const vsoHalSpi_t *pSpi,
                                     const uint8_t *pData, uint16_t len,
                                     uint32_t timeoutMs)
{
    if (pSpi != NULL && pSpi->pOps != NULL && pSpi->pOps->transmit != NULL)
    {
        return pSpi->pOps->transmit(pSpi->pCtx, pData, len, timeoutMs);
    }
    return false;
}

/**
 * @brief Starts an asynchronous DMA SPI transmit (returns false if unavailable
 *        or busy).
 */
static inline bool vsoHalSpiTransmitDma(const vsoHalSpi_t *pSpi,
                                        const uint8_t *pData, uint16_t len)
{
    if (pSpi != NULL && pSpi->pOps != NULL && pSpi->pOps->transmitDma != NULL)
    {
        return pSpi->pOps->transmitDma(pSpi->pCtx, pData, len);
    }
    return false;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_hal */
