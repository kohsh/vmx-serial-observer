/**
 * @file serial_uart.h
 * @brief Portable lock-free SPSC ring-buffer RX and interrupt-driven TX UART
 *        driver.
 *
 * Operates strictly on a caller-owned `vsoSerialUartDev_t` instance passed by
 * pointer and accesses UART registers via @ref vso_client_hal and OS primitives
 * via @ref vso_client_os.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/client_hal/uart.h>
#include <vso/client_os/os.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ========================================================================== */
/* Defines                                                                    */
/* ========================================================================== */

/** @brief RX ring-buffer capacity in bytes (must be a power of two). */
#define VSO_UART_RX_RING_SIZE (2048U)

/** @brief TX staging buffer capacity in bytes. */
#define VSO_UART_TX_BUF_SIZE (320U)

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

/** @brief Configuration passed to `vsoSerialUartInit()`. */
typedef struct vsoSerialUartConfig
{
    /** @brief Hardware UART config (used when `uart.pOps == NULL`). */
    const vsoHalUartConfig_t *pUartCfg;
    /** @brief Optional pre-bound UART interface (for host mocks). */
    vsoHalUart_t uart;
    /** @brief OS sync/critical-section handle. */
    vsoOs_t os;
    /**
     * @brief Optional pre-created binary semaphore (NULL -> created via OS).
     */
    vsoOsSem_t *pTxDoneSem;
    /** @brief Optional pre-created mutex (NULL -> created via OS). */
    vsoOsMutex_t *pTxMutex;
    /** @brief Optional opaque task handle notified on RX wake bytes. */
    vsoOsTask_t *pRxNotifyTask;
    /** @brief Delimiter byte triggering immediate RX task notification. */
    uint8_t rxWakeByte;
} vsoSerialUartConfig_t;

/** @brief Per-instance UART serial device owning its UART HAL object. */
typedef struct vsoSerialUartDev
{
    /** @brief Owned UART HAL object. */
    vsoHalUartObj_t uart;
    vsoOs_t         os;
    vsoOsSem_t     *pTxDoneSem;
    vsoOsMutex_t   *pTxMutex;
    vsoOsTask_t    *pRxNotifyTask;
    uint8_t         rxWakeByte;

    uint8_t           rxRing[VSO_UART_RX_RING_SIZE];
    volatile uint32_t rxHead;
    volatile uint32_t rxTail;

    uint8_t           txBuf[VSO_UART_TX_BUF_SIZE];
    volatile uint32_t txPos;
    volatile uint32_t txLen;
    bool              bInitialized;
} vsoSerialUartDev_t;

/* ========================================================================== */
/* Public Function Declarations                                               */
/* ========================================================================== */

/**
 * @brief Initializes a UART serial device instance and enables hardware RX
 *        interrupts.
 * @param pDev UART device instance pointer.
 * @param pCfg UART HAL, OS, and RTOS handle bindings.
 * @return true on success.
 */
bool vsoSerialUartInit(vsoSerialUartDev_t          *pDev,
                       const vsoSerialUartConfig_t *pCfg);

/**
 * @brief Registers or updates the opaque task handle notified when RX data
 *        arrives.
 */
void vsoSerialUartSetRxTask(vsoSerialUartDev_t *pDev,
                            vsoOsTask_t        *pRxNotifyTask);

/**
 * @brief Reads up to @p maxLen bytes from the lock-free RX ring buffer.
 * @return Number of bytes copied into @p pDst.
 */
size_t vsoSerialUartRead(vsoSerialUartDev_t *pDev, uint8_t *pDst,
                         size_t maxLen);

/**
 * @brief Transmits a complete buffer over UART (interrupt-driven when scheduler
 *        is running, polling otherwise).
 * @return true if the entire buffer was transmitted.
 */
bool vsoSerialUartWrite(vsoSerialUartDev_t *pDev, const uint8_t *pData,
                        size_t len);

/**
 * @brief Transmits a NUL-terminated debug log string over UART in chunks
 *        (thread-safe).
 */
void vsoSerialUartWriteStr(vsoSerialUartDev_t *pDev, const char *pStr);

/**
 * @brief Transmits a NUL-terminated string using blocking polling TX (safe in
 *        fatal fault handlers).
 */
void vsoSerialUartWritePollingStr(vsoSerialUartDev_t *pDev, const char *pStr);

/** @brief ISR hook invoked by the UART HAL when one RX byte has been received. */
void vsoSerialUartOnRxByteIsr(vsoSerialUartDev_t *pDev, uint8_t byte);

/**
 * @brief ISR hook invoked by the UART HAL when the TX data register is empty
 *        (TXE).
 */
void vsoSerialUartOnTxEmptyIsr(vsoSerialUartDev_t *pDev);

/** @brief Dispatches the owned UART hardware interrupt for @p pDev. */
void vsoSerialUartIrqHandler(vsoSerialUartDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
