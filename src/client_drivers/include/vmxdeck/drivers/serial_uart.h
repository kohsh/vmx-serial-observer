/**
 * @file serial_uart.h
 * @brief Portable lock-free SPSC ring-buffer RX and interrupt-driven TX UART
 *        driver.
 *
 * Operates strictly on a caller-owned `vmxDeckSerialUartDev_t` instance passed by
 * pointer and accesses UART registers via @ref vmxdeck_client_hal and OS primitives
 * via @ref vmxdeck_client_os.
 *
 * @addtogroup vmxdeck_client_drivers
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_hal/uart.h>
#include <vmxdeck/client_os/os.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief RX ring-buffer capacity in bytes (must be a power of two). */
#define VMXDECK_UART_RX_RING_SIZE (2048U)

/** @brief TX staging buffer capacity in bytes. */
#define VMXDECK_UART_TX_BUF_SIZE (320U)

/* ==== Types =============================================================== */

/** @brief Configuration passed to `vmxDeckSerialUartInit()`. */
typedef struct vmxDeckSerialUartConfig
{
    /** @brief Hardware UART config (used when `uart.pOps == NULL`). */
    const vmxDeckHalUartConfig_t *pUartCfg;
    /** @brief Optional pre-bound UART interface (for host mocks). */
    vmxDeckHalUart_t uart;
    /** @brief OS sync/critical-section handle. */
    vmxDeckOs_t os;
    /**
     * @brief Optional pre-created binary semaphore (NULL -> created via OS).
     */
    vmxDeckOsSem_t *pTxDoneSem;
    /** @brief Optional pre-created mutex (NULL -> created via OS). */
    vmxDeckOsMutex_t *pTxMutex;
    /** @brief Optional opaque task handle notified on RX wake bytes. */
    vmxDeckOsTask_t *pRxNotifyTask;
    /** @brief Delimiter byte triggering immediate RX task notification. */
    uint8_t rxWakeByte;
} vmxDeckSerialUartConfig_t;

/** @brief Per-instance UART serial device owning its UART HAL object. */
typedef struct vmxDeckSerialUartDev
{
    /** @brief Owned UART HAL object. */
    vmxDeckHalUartObj_t uart;
    vmxDeckOs_t         os;
    vmxDeckOsSem_t     *pTxDoneSem;
    vmxDeckOsMutex_t   *pTxMutex;
    vmxDeckOsTask_t    *pRxNotifyTask;
    uint8_t             rxWakeByte;

    uint8_t           rxRing[VMXDECK_UART_RX_RING_SIZE];
    volatile uint32_t rxHead;
    volatile uint32_t rxTail;

    uint8_t           txBuf[VMXDECK_UART_TX_BUF_SIZE];
    volatile uint32_t txPos;
    volatile uint32_t txLen;
    bool              bInitialized;
} vmxDeckSerialUartDev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes a UART serial device instance and enables hardware RX
 *        interrupts.
 * @param pDev UART device instance pointer.
 * @param pCfg UART HAL, OS, and RTOS handle bindings.
 * @return true on success.
 */
bool vmxDeckSerialUartInit(
    vmxDeckSerialUartDev_t          *pDev,
    const vmxDeckSerialUartConfig_t *pCfg
);

/**
 * @brief Registers or updates the opaque task handle notified when RX data
 *        arrives.
 */
void vmxDeckSerialUartSetRxTask(
    vmxDeckSerialUartDev_t *pDev,
    vmxDeckOsTask_t        *pRxNotifyTask
);

/**
 * @brief Reads up to @p maxLen bytes from the lock-free RX ring buffer.
 * @return Number of bytes copied into @p pDst.
 */
size_t vmxDeckSerialUartRead(
    vmxDeckSerialUartDev_t *pDev,
    uint8_t                *pDst,
    size_t                  maxLen
);

/**
 * @brief Transmits a complete buffer over UART (interrupt-driven when scheduler
 *        is running, polling otherwise).
 * @return true if the entire buffer was transmitted.
 */
bool vmxDeckSerialUartWrite(
    vmxDeckSerialUartDev_t *pDev,
    const uint8_t          *pData,
    size_t                  len
);

/**
 * @brief Transmits a NUL-terminated debug log string over UART in chunks
 *        (thread-safe).
 */
void vmxDeckSerialUartWriteStr(vmxDeckSerialUartDev_t *pDev, const char *pStr);

/**
 * @brief Transmits a NUL-terminated string using blocking polling TX (safe in
 *        fatal fault handlers).
 */
void vmxDeckSerialUartWritePollingStr(
    vmxDeckSerialUartDev_t *pDev,
    const char             *pStr
);

/** @brief ISR hook invoked by the UART HAL when one RX byte has been received. */
void vmxDeckSerialUartOnRxByteIsr(vmxDeckSerialUartDev_t *pDev, uint8_t byte);

/**
 * @brief ISR hook invoked by the UART HAL when the TX data register is empty
 *        (TXE).
 */
void vmxDeckSerialUartOnTxEmptyIsr(vmxDeckSerialUartDev_t *pDev);

/** @brief Dispatches the owned UART hardware interrupt for @p pDev. */
void vmxDeckSerialUartIrqHandler(vmxDeckSerialUartDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_drivers */
