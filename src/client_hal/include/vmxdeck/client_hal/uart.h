/**
 * @file uart.h
 * @brief Portable UART byte-stream HAL interface and opaque factory
 *        declaration.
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

/** @brief Opaque byte storage size for one concrete platform UART instance. */
#define VMXDECK_HAL_UART_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/** @brief ISR callback signature for received UART byte events. */
typedef void (*vmxDeckHalUartRxByteFn_t)(void *pCtx, uint8_t byte);

/** @brief ISR callback signature for UART TX-empty (TXE) events. */
typedef void (*vmxDeckHalUartTxEmptyFn_t)(void *pCtx);

/** @brief Operations table for a hardware UART peripheral. */
typedef struct vmxDeckHalUartOps
{
    bool (*enableRxIrq)(void *pCtx);
    void (*setTxIrq)(void *pCtx, bool bEnable);
    bool (*transmitBlocking)(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    );
    void (*writeByteIsr)(void *pCtx, uint8_t byte);
} vmxDeckHalUartOps_t;

/** @brief Bound UART peripheral interface (vtable + backend context). */
typedef struct vmxDeckHalUart
{
    /** Operations vtable. */
    const vmxDeckHalUartOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vmxDeckHalUart_t;

/**
 * @brief Caller-owned concrete UART HAL object
 *        (interface + opaque storage).
 */
typedef struct vmxDeckHalUartObj
{
    /** Bound polymorphic interface. */
    vmxDeckHalUart_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VMXDECK_HAL_UART_STORAGE_SIZE];
} vmxDeckHalUartObj_t;

/** @brief Portable UART instance identifiers. */
typedef enum vmxDeckUartId
{
    VMXDECK_UART_1 = 0U,
    VMXDECK_UART_2,
    VMXDECK_UART_6,
} vmxDeckUartId_t;

/** @brief Platform-neutral configuration for a hardware UART peripheral. */
typedef struct vmxDeckHalUartConfig
{
    vmxDeckUartId_t           uart;
    uint32_t                  baudrate;
    vmxDeckGpioAfPin_t        pinTx;
    vmxDeckGpioAfPin_t        pinRx;
    uint32_t                  irqPrio;
    vmxDeckHalUartRxByteFn_t  rxByteCb;
    vmxDeckHalUartTxEmptyFn_t txEmptyCb;
    void                     *pCbCtx;
} vmxDeckHalUartConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VMXDECK_HAL_BACKEND`.
 */
bool vmxDeckHalUartCreate(
    vmxDeckHalUartObj_t          *pObj,
    const vmxDeckHalUartConfig_t *pCfg
);

/** @brief Dispatches UART RX/error/TX interrupts for @p pObj. */
void vmxDeckHalUartIrqHandler(vmxDeckHalUartObj_t *pObj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_hal */
