/**
 * @file serial_uart.c
 * @brief Portable SPSC ring-buffer RX + interrupt-driven TX UART driver
 *        (zero globals).
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/drivers/serial_uart.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <string.h>

/* ========================================================================== */
/* Defines                                                                    */
/* ========================================================================== */

#define RX_RING_MASK      (VSO_UART_RX_RING_SIZE - 1U)
#define UART_POLL_TMO_MS  (250U)
#define UART_MUTEX_TMO_MS (250U)
#define UART_TX_TMO_MS    (500U)

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

static void s_uartRxByteCb(void *pCtx, uint8_t byte);
static void s_uartTxEmptyCb(void *pCtx);

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

bool vsoSerialUartInit(vsoSerialUartDev_t          *pDev,
                       const vsoSerialUartConfig_t *pCfg)
{
    if (pDev == NULL || pCfg == NULL)
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->uart.pOps != NULL)
    {
        pDev->uart.iface = pCfg->uart;
    }
    else if (pCfg->pUartCfg != NULL)
    {
        vsoHalUartConfig_t hwCfg = *pCfg->pUartCfg;
        hwCfg.rxByteCb           = s_uartRxByteCb;
        hwCfg.txEmptyCb          = s_uartTxEmptyCb;
        hwCfg.pCbCtx             = pDev;
        if (!vsoHalUartCreate(&pDev->uart, &hwCfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    pDev->os            = pCfg->os;
    pDev->pTxDoneSem    = pCfg->pTxDoneSem;
    pDev->pTxMutex      = pCfg->pTxMutex;
    pDev->pRxNotifyTask = pCfg->pRxNotifyTask;
    pDev->rxWakeByte    = pCfg->rxWakeByte;

    if (pDev->pTxDoneSem == NULL && pDev->os.pOps != NULL &&
        pDev->os.pOps->semCreateBinary != NULL)
    {
        pDev->pTxDoneSem = vsoOsSemCreateBinary(&pDev->os);
        if (pDev->pTxDoneSem == NULL)
        {
            return false;
        }
    }
    if (pDev->pTxMutex == NULL && pDev->os.pOps != NULL &&
        pDev->os.pOps->mutexCreate != NULL)
    {
        pDev->pTxMutex = vsoOsMutexCreate(&pDev->os);
        if (pDev->pTxMutex == NULL)
        {
            return false;
        }
    }

    if (pDev->uart.iface.pOps->enableRxIrq != NULL)
    {
        if (!pDev->uart.iface.pOps->enableRxIrq(pDev->uart.iface.pCtx))
        {
            return false;
        }
    }

    pDev->bInitialized = true;
    return true;
}

void vsoSerialUartSetRxTask(vsoSerialUartDev_t *pDev,
                            vsoOsTask_t        *pRxNotifyTask)
{
    if (pDev == NULL)
    {
        return;
    }

    vsoOsEnterCritical(&pDev->os);
    pDev->pRxNotifyTask = pRxNotifyTask;
    vsoOsExitCritical(&pDev->os);
}

size_t vsoSerialUartRead(vsoSerialUartDev_t *pDev, uint8_t *pDst, size_t maxLen)
{
    if (pDev == NULL || !pDev->bInitialized || pDst == NULL || maxLen == 0U)
    {
        return 0U;
    }

    size_t   count = 0U;
    uint32_t tail  = pDev->rxTail;
    uint32_t head  = pDev->rxHead;

    while (count < maxLen && tail != head)
    {
        pDst[count++] = pDev->rxRing[tail & RX_RING_MASK];
        tail++;
    }

    pDev->rxTail = tail;
    return count;
}

bool vsoSerialUartWrite(vsoSerialUartDev_t *pDev, const uint8_t *pData,
                        size_t len)
{
    if (pDev == NULL || !pDev->bInitialized || pData == NULL || len == 0U ||
        len > VSO_UART_TX_BUF_SIZE)
    {
        return false;
    }

    if (!vsoOsIsSchedulerRunning(&pDev->os) || pDev->pTxDoneSem == NULL ||
        pDev->uart.iface.pOps->setTxIrq == NULL)
    {
        if (pDev->uart.iface.pOps->transmitBlocking == NULL)
        {
            return false;
        }
        return pDev->uart.iface.pOps->transmitBlocking(
            pDev->uart.iface.pCtx, pData, (uint16_t)len, UART_POLL_TMO_MS);
    }

    if (!vsoOsMutexLock(&pDev->os, pDev->pTxMutex, UART_MUTEX_TMO_MS))
    {
        return false;
    }

    memcpy(pDev->txBuf, pData, len);
    pDev->txPos = 0U;
    pDev->txLen = (uint32_t)len;

    /* Ensure semaphore is clear before arming TXE interrupt. */
    (void)vsoOsSemTake(&pDev->os, pDev->pTxDoneSem, 0U);
    pDev->uart.iface.pOps->setTxIrq(pDev->uart.iface.pCtx, true);

    bool bOk = vsoOsSemTake(&pDev->os, pDev->pTxDoneSem, UART_TX_TMO_MS);
    if (!bOk)
    {
        pDev->uart.iface.pOps->setTxIrq(pDev->uart.iface.pCtx, false);
        pDev->txLen = 0U;
    }

    vsoOsMutexUnlock(&pDev->os, pDev->pTxMutex);
    return bOk;
}

void vsoSerialUartWriteStr(vsoSerialUartDev_t *pDev, const char *pStr)
{
    if (pDev == NULL || !pDev->bInitialized || pStr == NULL)
    {
        return;
    }

    size_t len = strlen(pStr);
    size_t off = 0U;
    while (off < len)
    {
        size_t chunk = len - off;
        if (chunk > VSO_UART_TX_BUF_SIZE)
        {
            chunk = VSO_UART_TX_BUF_SIZE;
        }
        (void)vsoSerialUartWrite(pDev, (const uint8_t *)&pStr[off], chunk);
        off += chunk;
    }
}

void vsoSerialUartWritePollingStr(vsoSerialUartDev_t *pDev, const char *pStr)
{
    if (pDev == NULL || !pDev->bInitialized || pStr == NULL ||
        pDev->uart.iface.pOps == NULL ||
        pDev->uart.iface.pOps->transmitBlocking == NULL)
    {
        return;
    }

    size_t len = strlen(pStr);
    if (len > 0U)
    {
        (void)pDev->uart.iface.pOps->transmitBlocking(
            pDev->uart.iface.pCtx, (const uint8_t *)pStr, (uint16_t)len, 100U);
    }
}

void vsoSerialUartOnRxByteIsr(vsoSerialUartDev_t *pDev, uint8_t byte)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    uint32_t head = pDev->rxHead;
    if ((head - pDev->rxTail) < VSO_UART_RX_RING_SIZE)
    {
        pDev->rxRing[head & RX_RING_MASK] = byte;
        pDev->rxHead                      = head + 1U;
    }

    /*
     * Notify RX task on configured wake delimiter byte or every 64 bytes to
     * batch wakeups.
     */
    if (pDev->pRxNotifyTask != NULL &&
        (byte == pDev->rxWakeByte ||
         ((pDev->rxHead - pDev->rxTail) & 63U) == 0U))
    {
        vsoOsTaskNotifyGiveFromIsr(&pDev->os, pDev->pRxNotifyTask);
    }
}

void vsoSerialUartOnTxEmptyIsr(vsoSerialUartDev_t *pDev)
{
    if (pDev == NULL || !pDev->bInitialized || pDev->uart.iface.pOps == NULL)
    {
        return;
    }

    if (pDev->txPos < pDev->txLen &&
        pDev->uart.iface.pOps->writeByteIsr != NULL)
    {
        pDev->uart.iface.pOps->writeByteIsr(pDev->uart.iface.pCtx,
                                            pDev->txBuf[pDev->txPos++]);
    }
    if (pDev->txPos >= pDev->txLen)
    {
        if (pDev->uart.iface.pOps->setTxIrq != NULL)
        {
            pDev->uart.iface.pOps->setTxIrq(pDev->uart.iface.pCtx, false);
        }
        vsoOsSemGiveFromIsr(&pDev->os, pDev->pTxDoneSem);
    }
}

void vsoSerialUartIrqHandler(vsoSerialUartDev_t *pDev)
{
    if (pDev != NULL)
    {
        vsoHalUartIrqHandler(&pDev->uart);
    }
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

static void s_uartRxByteCb(void *pCtx, uint8_t byte)
{
    vsoSerialUartOnRxByteIsr((vsoSerialUartDev_t *)pCtx, byte);
}

static void s_uartTxEmptyCb(void *pCtx)
{
    vsoSerialUartOnTxEmptyIsr((vsoSerialUartDev_t *)pCtx);
}
