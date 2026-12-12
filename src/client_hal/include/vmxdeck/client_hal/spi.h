/**
 * @file spi.h
 * @brief Portable SPI master TX (polling + optional DMA) HAL interface and
 *        factory.
 *
 * @addtogroup vmxdeck_client_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_hal/gpio.h>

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
#define VMXDECK_HAL_SPI_STORAGE_SIZE (320U)

/* ==== Types =============================================================== */

/**
 * @brief Callback invoked in ISR context when an SPI DMA TX transfer completes.
 */
typedef void (*vmxDeckHalSpiTxCpltFn_t)(void *pCtx);

/** @brief Operations table for an 8-bit SPI master transmitter. */
typedef struct vmxDeckHalSpiOps
{
    bool (*transmit)(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    );
    bool (*transmitDma)(void *pCtx, const uint8_t *pData, uint16_t len);
} vmxDeckHalSpiOps_t;

/** @brief Bound SPI bus interface (vtable + backend context pointer). */
typedef struct vmxDeckHalSpi
{
    /** Operations vtable. */
    const vmxDeckHalSpiOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vmxDeckHalSpi_t;

/**
 * @brief Caller-owned concrete SPI + TX DMA HAL object
 *        (interface + opaque storage).
 */
typedef struct vmxDeckHalSpiObj
{
    /** Bound polymorphic interface. */
    vmxDeckHalSpi_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VMXDECK_HAL_SPI_STORAGE_SIZE];
} vmxDeckHalSpiObj_t;

/** @brief Portable SPI bus instance identifiers. */
typedef enum vmxDeckSpiId
{
    VMXDECK_SPI_1 = 0U,
    VMXDECK_SPI_2,
    VMXDECK_SPI_3,
} vmxDeckSpiId_t;

/** @brief Portable SPI clock divider prescaler options. */
typedef enum vmxDeckSpiPrescaler
{
    VMXDECK_SPI_PRESCALER_2 = 0U,
    VMXDECK_SPI_PRESCALER_4,
    VMXDECK_SPI_PRESCALER_8,
    VMXDECK_SPI_PRESCALER_16,
    VMXDECK_SPI_PRESCALER_32,
    VMXDECK_SPI_PRESCALER_64,
    VMXDECK_SPI_PRESCALER_128,
    VMXDECK_SPI_PRESCALER_256,
} vmxDeckSpiPrescaler_t;

/**
 * @brief Portable SPI DMA stream binding descriptor
 *        (`bEnabled == false` disables DMA).
 */
typedef struct vmxDeckSpiDmaConfig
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
} vmxDeckSpiDmaConfig_t;

/**
 * @brief Platform-neutral configuration for an SPI master + optional TX DMA
 *        stream.
 */
typedef struct vmxDeckHalSpiConfig
{
    vmxDeckSpiId_t          spi;
    vmxDeckSpiPrescaler_t   prescaler;
    vmxDeckGpioAfPin_t      pinSck;
    vmxDeckGpioAfPin_t      pinMosi;
    vmxDeckSpiDmaConfig_t   dmaTx;
    vmxDeckHalSpiTxCpltFn_t txCpltCb;
    void                   *pTxCpltCtx;
} vmxDeckHalSpiConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VMXDECK_HAL_BACKEND`.
 */
bool vmxDeckHalSpiCreate(
    vmxDeckHalSpiObj_t          *pObj,
    const vmxDeckHalSpiConfig_t *pCfg
);

/** @brief Dispatches the TX DMA stream interrupt for @p pObj. */
void vmxDeckHalSpiDmaTxIrqHandler(vmxDeckHalSpiObj_t *pObj);

/** @brief Dispatches the SPI peripheral interrupt for @p pObj. */
void vmxDeckHalSpiIrqHandler(vmxDeckHalSpiObj_t *pObj);

/** @brief Performs a blocking SPI transmit on a bound SPI bus. */
static inline bool
vmxDeckHalSpiTransmit(
    const vmxDeckHalSpi_t *pSpi,
    const uint8_t         *pData,
    uint16_t               len,
    uint32_t               timeoutMs
)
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
static inline bool
vmxDeckHalSpiTransmitDma(
    const vmxDeckHalSpi_t *pSpi,
    const uint8_t         *pData,
    uint16_t               len
)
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

/** @} */ /* end of vmxdeck_client_hal */
