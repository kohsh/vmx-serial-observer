/**
 * @file uart.h
 * @brief Portable UART byte-stream HAL interface and opaque factory
 *        declaration.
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

/** @brief Opaque byte storage size for one concrete platform UART instance. */
#define VSO_HAL_UART_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/** @brief ISR callback signature for received UART byte events. */
typedef void (*vsoHalUartRxByteFn_t)(void *pCtx, uint8_t byte);

/** @brief ISR callback signature for UART TX-empty (TXE) events. */
typedef void (*vsoHalUartTxEmptyFn_t)(void *pCtx);

/** @brief Operations table for a hardware UART peripheral. */
typedef struct vsoHalUartOps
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
} vsoHalUartOps_t;

/** @brief Bound UART peripheral interface (vtable + backend context). */
typedef struct vsoHalUart
{
    /** Operations vtable. */
    const vsoHalUartOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vsoHalUart_t;

/**
 * @brief Caller-owned concrete UART HAL object
 *        (interface + opaque storage).
 */
typedef struct vsoHalUartObj
{
    /** Bound polymorphic interface. */
    vsoHalUart_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VSO_HAL_UART_STORAGE_SIZE];
} vsoHalUartObj_t;

/** @brief Portable UART instance identifiers. */
typedef enum vsoUartId
{
    VSO_UART_1 = 0U,
    VSO_UART_2,
    VSO_UART_6,
} vsoUartId_t;

/** @brief Platform-neutral configuration for a hardware UART peripheral. */
typedef struct vsoHalUartConfig
{
    vsoUartId_t           uart;
    uint32_t              baudrate;
    vsoGpioAfPin_t        pinTx;
    vsoGpioAfPin_t        pinRx;
    uint32_t              irqPrio;
    vsoHalUartRxByteFn_t  rxByteCb;
    vsoHalUartTxEmptyFn_t txEmptyCb;
    void                 *pCbCtx;
} vsoHalUartConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VSO_HAL_BACKEND`.
 */
bool vsoHalUartCreate(vsoHalUartObj_t *pObj, const vsoHalUartConfig_t *pCfg);

/** @brief Dispatches UART RX/error/TX interrupts for @p pObj. */
void vsoHalUartIrqHandler(vsoHalUartObj_t *pObj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_hal */
