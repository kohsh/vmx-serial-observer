/**
 * @file serial_usb.c
 * @brief Portable zero-allocation USB 2.0 Full-Speed CDC-ACM driver (zero
 *        global state).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/drivers/serial_usb.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>
#include <string.h>

/* ==== Defines ============================================================= */

#define USB_RX_RING_MASK    (VMXDECK_USB_RX_RING_SIZE - 1U)
#define USB_EP0_MAX_PKT     (64U)
#define USB_CDC_CMD_MAX_PKT (8U)

#define USB_EP_CDC_OUT (0x01U)
#define USB_EP_CDC_IN  (0x81U)
#define USB_EP_CDC_CMD (0x82U)

/* USB 2.0 Standard Request Codes */
#define USB_REQ_GET_STATUS        (0x00U)
#define USB_REQ_CLEAR_FEATURE     (0x01U)
#define USB_REQ_SET_FEATURE       (0x03U)
#define USB_REQ_SET_ADDRESS       (0x05U)
#define USB_REQ_GET_DESCRIPTOR    (0x06U)
#define USB_REQ_GET_CONFIGURATION (0x08U)
#define USB_REQ_SET_CONFIGURATION (0x09U)
#define USB_REQ_GET_INTERFACE     (0x0AU)
#define USB_REQ_SET_INTERFACE     (0x0BU)

/* USB Descriptor Types */
#define USB_DESC_TYPE_DEVICE (0x01U)
#define USB_DESC_TYPE_CONFIG (0x02U)
#define USB_DESC_TYPE_STRING (0x03U)

/* USB CDC-ACM Class Request Codes */
#define CDC_REQ_SET_LINE_CODING        (0x20U)
#define CDC_REQ_GET_LINE_CODING        (0x21U)
#define CDC_REQ_SET_CONTROL_LINE_STATE (0x22U)
#define CDC_REQ_SEND_BREAK             (0x23U)

/* ==== Forward Declarations ================================================ */

static bool s_isValidUsbString(const char *pStr, size_t maxLen);
static uint16_t
s_buildAsciiStringDesc(const char *pAscii, uint8_t *pDst, size_t maxDst);
static void s_formatUidSerial(
    const vmxDeckSerialUsbDev_t *pDev,
    char                        *pOut,
    size_t                       outSize
);
static void s_ep0SendNextChunk(vmxDeckSerialUsbDev_t *pDev);
static void s_ep0StartDataIn(
    vmxDeckSerialUsbDev_t *pDev,
    const uint8_t         *pData,
    uint16_t               len,
    uint16_t               reqLen
);
static void s_ep0SendStatusIn(vmxDeckSerialUsbDev_t *pDev);
static void s_ep0Stall(vmxDeckSerialUsbDev_t *pDev);
static void s_releaseTxWaiterFromIsr(vmxDeckSerialUsbDev_t *pDev);
static void
s_postUsbEventFromIsr(vmxDeckSerialUsbDev_t *pDev, uint32_t eventBits);
static void s_handleGetDescriptor(
    vmxDeckSerialUsbDev_t *pDev,
    uint16_t               wValue,
    uint16_t               wLength
);
static void s_handleStandardSetup(
    vmxDeckSerialUsbDev_t *pDev,
    uint8_t                bmReqType,
    uint8_t                request,
    uint16_t               wValue,
    uint16_t               wIndex,
    uint16_t               wLength
);
static void s_handleCdcClassSetup(
    vmxDeckSerialUsbDev_t *pDev,
    uint8_t                request,
    uint16_t               wValue,
    uint16_t               wLength
);
static void s_usbResetCb(void *pCtx);
static void s_usbDisconnectCb(void *pCtx);
static void s_usbSuspendCb(void *pCtx);
static void s_usbSetupCb(void *pCtx, const uint8_t setup[8]);
static void s_usbDataInCb(void *pCtx, uint8_t epNum);
static void s_usbDataOutCb(void *pCtx, uint8_t epNum);

/* ==== Immutable USB 2.0 Full-Speed CDC-ACM Descriptors ==================== */

static const uint8_t deviceDescTemplate[18] = {
    18U,                  /* bLength */
    USB_DESC_TYPE_DEVICE, /* bDescriptorType */
    0x00U,
    0x02U,           /* bcdUSB = 2.00 */
    0x02U,           /* bDeviceClass = Communications (CDC) */
    0x02U,           /* bDeviceSubClass = ACM */
    0x00U,           /* bDeviceProtocol = None */
    USB_EP0_MAX_PKT, /* bMaxPacketSize0 = 64 */
    0x00U,
    0x00U, /* idVendor  (patched from pCfg->vid) */
    0x00U,
    0x00U, /* idProduct (patched from pCfg->pid) */
    0x00U,
    0x02U, /* bcdDevice = 2.00 */
    1U,    /* iManufacturer */
    2U,    /* iProduct */
    3U,    /* iSerialNumber */
    1U,    /* bNumConfigurations */
};

static const uint8_t configDesc[67] = {
    /* Configuration Descriptor (9 bytes) */
    9U,
    USB_DESC_TYPE_CONFIG,
    67U,
    0U,    /* wTotalLength = 67 */
    2U,    /* bNumInterfaces = 2 (CDC Control + CDC Data) */
    1U,    /* bConfigurationValue = 1 */
    0U,    /* iConfiguration */
    0x80U, /* bmAttributes = Bus Powered */
    250U,  /* bMaxPower = 500 mA */

    /* Interface 0: CDC Communications Class (9 bytes) */
    9U,
    0x04U,
    0U,    /* bInterfaceNumber = 0 */
    0U,    /* bAlternateSetting = 0 */
    1U,    /* bNumEndpoints = 1 */
    0x02U, /* bInterfaceClass = CDC */
    0x02U, /* bInterfaceSubClass = Abstract Control Model */
    0x01U, /* bInterfaceProtocol = Common AT commands */
    0U,    /* iInterface */

    /* CDC Header Functional Descriptor (5 bytes) */
    5U,
    0x24U,
    0x00U,
    0x10U,
    0x01U,

    /* CDC Call Management Functional Descriptor (5 bytes) */
    5U,
    0x24U,
    0x01U,
    0x00U,
    1U,

    /*
     * CDC ACM Functional Descriptor (4 bytes):
     * Line Coding + Control Line State
     */
    4U,
    0x24U,
    0x02U,
    0x02U,

    /* CDC Union Functional Descriptor (5 bytes): Master=0, Slave=1 */
    5U,
    0x24U,
    0x06U,
    0U,
    1U,

    /* Endpoint 2 IN: Interrupt Notification (7 bytes) */
    7U,
    0x05U,
    USB_EP_CDC_CMD, /* bEndpointAddress = 0x82 (EP2 IN) */
    0x03U,          /* bmAttributes = Interrupt */
    USB_CDC_CMD_MAX_PKT,
    0U,
    16U, /* bInterval = 16 ms */

    /* Interface 1: CDC Data Class (9 bytes) */
    9U,
    0x04U,
    1U,    /* bInterfaceNumber = 1 */
    0U,    /* bAlternateSetting = 0 */
    2U,    /* bNumEndpoints = 2 */
    0x0AU, /* bInterfaceClass = CDC Data */
    0x00U, /* bInterfaceSubClass */
    0x00U, /* bInterfaceProtocol */
    0U,    /* iInterface */

    /* Endpoint 1 OUT: Bulk Data from Host (7 bytes) */
    7U,
    0x05U,
    USB_EP_CDC_OUT, /* bEndpointAddress = 0x01 (EP1 OUT) */
    0x02U,          /* bmAttributes = Bulk */
    VMXDECK_USB_CDC_DATA_MAX_PKT,
    0U,
    0U,

    /* Endpoint 1 IN: Bulk Data to Host (7 bytes) */
    7U,
    0x05U,
    USB_EP_CDC_IN, /* bEndpointAddress = 0x81 (EP1 IN) */
    0x02U,         /* bmAttributes = Bulk */
    VMXDECK_USB_CDC_DATA_MAX_PKT,
    0U,
    0U,
};

static const uint8_t langIdDesc[4] = {
    4U,
    USB_DESC_TYPE_STRING,
    0x09U,
    0x04U, /* English (US) */
};

static const uint8_t defaultLineCoding[7] = {
    0x00U, 0xC2U, 0x01U, 0x00U, /* 115200 LE */
    0x00U,                      /* 1 stop bit */
    0x00U,                      /* No parity */
    0x08U,                      /* 8 data bits */
};

static const vmxDeckHalUsbPcdCallbacks_t usbPcdCallbacks = {
    .onReset      = s_usbResetCb,
    .onDisconnect = s_usbDisconnectCb,
    .onSuspend    = s_usbSuspendCb,
    .onSetup      = s_usbSetupCb,
    .onDataIn     = s_usbDataInCb,
    .onDataOut    = s_usbDataOutCb,
};

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckSerialUsbInit
(
    vmxDeckSerialUsbDev_t          *pDev,
    const vmxDeckSerialUsbConfig_t *pCfg
)
{
    if (pDev == NULL || pCfg == NULL ||
        !s_isValidUsbString(pCfg->pManufacturer, SIZE_MAX) ||
        !s_isValidUsbString(pCfg->pProduct, SIZE_MAX) ||
        !s_isValidUsbString(
            pCfg->pSerialPrefix, VMXDECK_USB_SERIAL_PREFIX_MAX_LEN
        ))
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->pcd.pOps != NULL)
    {
        pDev->pcd.iface = pCfg->pcd;
    }
    else if (pCfg->pPcdCfg != NULL)
    {
        vmxDeckHalUsbPcdConfig_t hwCfg = *pCfg->pPcdCfg;
        hwCfg.pCallbacks               = &usbPcdCallbacks;
        hwCfg.pCbCtx                   = pDev;
        if (!vmxDeckHalUsbPcdCreate(&pDev->pcd, &hwCfg))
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
    memcpy(pDev->deviceDesc, deviceDescTemplate, sizeof(pDev->deviceDesc));
    pDev->deviceDesc[8]  = (uint8_t)(pCfg->vid & 0xFFU);
    pDev->deviceDesc[9]  = (uint8_t)(((uint32_t)pCfg->vid >> 8U) & 0xFFU);
    pDev->deviceDesc[10] = (uint8_t)(pCfg->pid & 0xFFU);
    pDev->deviceDesc[11] = (uint8_t)(((uint32_t)pCfg->pid >> 8U) & 0xFFU);
    pDev->pManufacturer  = pCfg->pManufacturer;
    pDev->pProduct       = pCfg->pProduct;
    pDev->pSerialPrefix  = pCfg->pSerialPrefix;
    memcpy(pDev->lineCoding, defaultLineCoding, sizeof(defaultLineCoding));

    if (pDev->pcd.iface.pOps->isHwPresent == NULL ||
        !pDev->pcd.iface.pOps->isHwPresent(pDev->pcd.iface.pCtx))
    {
        pDev->bUsbPresent = false;
        return false;
    }
    pDev->bUsbPresent = true;

    if (pDev->pTxDoneSem == NULL && pDev->os.pOps != NULL &&
        pDev->os.pOps->semCreateBinary != NULL)
    {
        pDev->pTxDoneSem = vmxDeckOsSemCreateBinary(&pDev->os);
        if (pDev->pTxDoneSem == NULL)
        {
            return false;
        }
    }
    if (pDev->pTxMutex == NULL && pDev->os.pOps != NULL &&
        pDev->os.pOps->mutexCreate != NULL)
    {
        pDev->pTxMutex = vmxDeckOsMutexCreate(&pDev->os);
        if (pDev->pTxMutex == NULL)
        {
            return false;
        }
    }

    if (pDev->pcd.iface.pOps->start == NULL ||
        !pDev->pcd.iface.pOps->start(pDev->pcd.iface.pCtx))
    {
        return false;
    }

    return true;
}

void
vmxDeckSerialUsbSetRxTask
(
    vmxDeckSerialUsbDev_t *pDev,
    vmxDeckOsTask_t       *pRxNotifyTask
)
{
    if (pDev == NULL)
    {
        return;
    }

    vmxDeckOsEnterCritical(&pDev->os);
    pDev->pRxNotifyTask = pRxNotifyTask;
    vmxDeckOsExitCritical(&pDev->os);
}

bool
vmxDeckSerialUsbIsPresent
(
    const vmxDeckSerialUsbDev_t *pDev
)
{
    return (pDev != NULL) && pDev->bUsbPresent;
}

bool
vmxDeckSerialUsbIsReady
(
    const vmxDeckSerialUsbDev_t *pDev
)
{
    return (pDev != NULL) && pDev->bUsbPresent && pDev->bUsbConfigured;
}

bool
vmxDeckSerialUsbIsDtrActive
(
    const vmxDeckSerialUsbDev_t *pDev
)
{
    return (pDev != NULL) && pDev->bUsbPresent && pDev->bUsbConfigured &&
           pDev->bUsbDtr;
}

uint32_t
vmxDeckSerialUsbTakeEvents
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    if (pDev == NULL)
    {
        return 0U;
    }

    vmxDeckOsEnterCritical(&pDev->os);
    uint32_t ev     = pDev->usbEvents;
    pDev->usbEvents = 0U;
    vmxDeckOsExitCritical(&pDev->os);
    return ev;
}

size_t
vmxDeckSerialUsbRead
(
    vmxDeckSerialUsbDev_t *pDev,
    uint8_t               *pDst,
    size_t                 maxLen
)
{
    if (pDev == NULL || pDst == NULL || maxLen == 0U)
    {
        return 0U;
    }

    size_t   count = 0U;
    uint32_t tail  = pDev->rxTail;
    uint32_t head  = pDev->rxHead;

    while (count < maxLen && tail != head)
    {
        pDst[count++] = pDev->rxRing[tail & USB_RX_RING_MASK];
        tail++;
    }

    pDev->rxTail = tail;
    return count;
}

bool
vmxDeckSerialUsbWrite
(
    vmxDeckSerialUsbDev_t *pDev,
    const uint8_t         *pData,
    size_t                 len
)
{
    if (!vmxDeckSerialUsbIsReady(pDev) || pData == NULL || len == 0U ||
        len > VMXDECK_USB_TX_BUF_SIZE)
    {
        return false;
    }

    if (!vmxDeckOsIsSchedulerRunning(&pDev->os))
    {
        return false;
    }

    if (!vmxDeckOsMutexLock(&pDev->os, pDev->pTxMutex, 50U))
    {
        return false;
    }

    if (!vmxDeckSerialUsbIsReady(pDev))
    {
        vmxDeckOsMutexUnlock(&pDev->os, pDev->pTxMutex);
        return false;
    }

    /*
     * If a previous packet is still waiting in EP1 IN, wait briefly for it to
     * drain.
     */
    if (pDev->bTxBusy &&
        (!vmxDeckOsSemTake(&pDev->os, pDev->pTxDoneSem, 50U) || pDev->bTxBusy))
    {
        vmxDeckOsMutexUnlock(&pDev->os, pDev->pTxMutex);
        return false;
    }

    memcpy(pDev->txBuf, pData, len);
    pDev->bTxNeedsZlp = ((len % VMXDECK_USB_CDC_DATA_MAX_PKT) == 0U);
    pDev->bTxBusy     = true;

    (void)vmxDeckOsSemTake(&pDev->os, pDev->pTxDoneSem, 0U);
    if (!pDev->pcd.iface.pOps->epTransmit(
            pDev->pcd.iface.pCtx, USB_EP_CDC_IN, pDev->txBuf, (uint32_t)len
        ))
    {
        pDev->bTxBusy     = false;
        pDev->bTxNeedsZlp = false;
        vmxDeckOsMutexUnlock(&pDev->os, pDev->pTxMutex);
        return false;
    }

    bool bOk = vmxDeckOsSemTake(&pDev->os, pDev->pTxDoneSem, 50U);
    vmxDeckOsMutexUnlock(&pDev->os, pDev->pTxMutex);
    return bOk;
}

void
vmxDeckSerialUsbOnResetIsr
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    if (pDev == NULL || pDev->pcd.iface.pOps == NULL)
    {
        return;
    }

    bool bWasActive      = pDev->bUsbConfigured || pDev->bUsbDtr;
    pDev->bUsbConfigured = false;
    pDev->bUsbDtr        = false;
    pDev->ep0State       = VMXDECK_USB_EP0_IDLE;
    pDev->pcd.iface.pOps->epFlush(pDev->pcd.iface.pCtx, USB_EP_CDC_IN);
    s_releaseTxWaiterFromIsr(pDev);
    if (bWasActive)
    {
        s_postUsbEventFromIsr(pDev, VMXDECK_USB_EVENT_DISCONNECTED);
    }

    pDev->pcd.iface.pOps->epOpen(
        pDev->pcd.iface.pCtx, 0x00U, USB_EP0_MAX_PKT, VMXDECK_USB_EP_TYPE_CTRL
    );
    pDev->pcd.iface.pOps->epOpen(
        pDev->pcd.iface.pCtx, 0x80U, USB_EP0_MAX_PKT, VMXDECK_USB_EP_TYPE_CTRL
    );
}

void
vmxDeckSerialUsbOnDisconnectIsr
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    if (pDev == NULL || pDev->pcd.iface.pOps == NULL)
    {
        return;
    }

    pDev->bUsbConfigured = false;
    pDev->bUsbDtr        = false;
    pDev->pcd.iface.pOps->epFlush(pDev->pcd.iface.pCtx, USB_EP_CDC_IN);
    s_releaseTxWaiterFromIsr(pDev);
    s_postUsbEventFromIsr(pDev, VMXDECK_USB_EVENT_DISCONNECTED);
}

void
vmxDeckSerialUsbOnSuspendIsr
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    if (pDev == NULL || pDev->pcd.iface.pOps == NULL)
    {
        return;
    }

    bool bWasActive      = pDev->bUsbConfigured || pDev->bUsbDtr;
    pDev->bUsbConfigured = false;
    pDev->bUsbDtr        = false;
    pDev->pcd.iface.pOps->epFlush(pDev->pcd.iface.pCtx, USB_EP_CDC_IN);
    s_releaseTxWaiterFromIsr(pDev);
    if (bWasActive)
    {
        s_postUsbEventFromIsr(pDev, VMXDECK_USB_EVENT_DISCONNECTED);
    }
}

void
vmxDeckSerialUsbOnSetupIsr
(
    vmxDeckSerialUsbDev_t *pDev,
    const uint8_t          setup[8]
)
{
    if (pDev == NULL || pDev->pcd.iface.pOps == NULL || setup == NULL)
    {
        return;
    }

    uint8_t  bmReqType = setup[0];
    uint8_t  request   = setup[1];
    uint16_t wValue =
        (uint16_t)((uint32_t)setup[2] | ((uint32_t)setup[3] << 8U));
    uint16_t wIndex =
        (uint16_t)((uint32_t)setup[4] | ((uint32_t)setup[5] << 8U));
    uint16_t wLength =
        (uint16_t)((uint32_t)setup[6] | ((uint32_t)setup[7] << 8U));
    uint8_t reqType = bmReqType & 0x60U;

    if (reqType == 0x00U)
    {
        s_handleStandardSetup(
            pDev, bmReqType, request, wValue, wIndex, wLength
        );
        return;
    }

    if (reqType == 0x20U)
    {
        s_handleCdcClassSetup(pDev, request, wValue, wLength);
        return;
    }

    s_ep0Stall(pDev);
}

void
vmxDeckSerialUsbOnDataInIsr
(
    vmxDeckSerialUsbDev_t *pDev,
    uint8_t                epNum
)
{
    if (pDev == NULL || pDev->pcd.iface.pOps == NULL)
    {
        return;
    }

    if (epNum == 0U)
    {
        if (pDev->ep0State == VMXDECK_USB_EP0_DATA_IN)
        {
            if (pDev->ep0Remain > 0U)
            {
                s_ep0SendNextChunk(pDev);
            }
            else if (pDev->bEp0NeedsZlp)
            {
                pDev->bEp0NeedsZlp = false;
                (void)pDev->pcd.iface.pOps->epTransmit(
                    pDev->pcd.iface.pCtx, 0x00U, NULL, 0U
                );
            }
            else
            {
                pDev->ep0State = VMXDECK_USB_EP0_STATUS_OUT;
                (void)pDev->pcd.iface.pOps->epReceive(
                    pDev->pcd.iface.pCtx, 0x00U, NULL, 0U
                );
            }
        }
        else if (pDev->ep0State == VMXDECK_USB_EP0_STATUS_IN)
        {
            pDev->ep0State = VMXDECK_USB_EP0_IDLE;
        }
        return;
    }

    if (epNum == (USB_EP_CDC_IN & 0x0FU))
    {
        if (pDev->bTxNeedsZlp)
        {
            pDev->bTxNeedsZlp = false;
            (void)pDev->pcd.iface.pOps->epTransmit(
                pDev->pcd.iface.pCtx, USB_EP_CDC_IN, NULL, 0U
            );
            return;
        }
        s_releaseTxWaiterFromIsr(pDev);
    }
}

void
vmxDeckSerialUsbOnDataOutIsr
(
    vmxDeckSerialUsbDev_t *pDev,
    uint8_t                epNum
)
{
    if (pDev == NULL || pDev->pcd.iface.pOps == NULL)
    {
        return;
    }

    if (epNum == 0U)
    {
        if (pDev->ep0State == VMXDECK_USB_EP0_DATA_OUT_LINE_CODING)
        {
            memcpy(pDev->lineCoding, pDev->lineCodingRx, 7U);
            s_ep0SendStatusIn(pDev);
        }
        else
        {
            pDev->ep0State = VMXDECK_USB_EP0_IDLE;
        }
        return;
    }

    if (epNum == (USB_EP_CDC_OUT & 0x0FU))
    {
        uint32_t rxCount = pDev->pcd.iface.pOps->epGetRxCount(
            pDev->pcd.iface.pCtx, USB_EP_CDC_OUT
        );
        if (rxCount > VMXDECK_USB_CDC_DATA_MAX_PKT)
        {
            rxCount = VMXDECK_USB_CDC_DATA_MAX_PKT;
        }
        for (uint32_t i = 0U; i < rxCount; ++i)
        {
            uint8_t  byte = pDev->ep1OutBuf[i];
            uint32_t head = pDev->rxHead;
            if ((head - pDev->rxTail) < VMXDECK_USB_RX_RING_SIZE)
            {
                pDev->rxRing[head & USB_RX_RING_MASK] = byte;
                pDev->rxHead                          = head + 1U;
            }
        }

        /* Re-arm Bulk OUT immediately to keep USB throughput high. */
        (void)pDev->pcd.iface.pOps->epReceive(
            pDev->pcd.iface.pCtx, USB_EP_CDC_OUT, pDev->ep1OutBuf,
            VMXDECK_USB_CDC_DATA_MAX_PKT
        );

        if (pDev->pRxNotifyTask != NULL && rxCount > 0U)
        {
            vmxDeckOsTaskNotifyGiveFromIsr(&pDev->os, pDev->pRxNotifyTask);
        }
    }
}

void
vmxDeckSerialUsbIrqHandler
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    if (pDev != NULL)
    {
        vmxDeckHalUsbPcdIrqHandler(&pDev->pcd);
    }
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isValidUsbString
(
    const char *pStr,
    size_t      maxLen
)
{
    if (pStr == NULL || pStr[0] == '\0')
    {
        return false;
    }
    size_t len = 0U;
    while (pStr[len] != '\0')
    {
        if (++len > maxLen)
        {
            return false;
        }
    }
    return true;
}

static uint16_t
s_buildAsciiStringDesc
(
    const char *pAscii,
    uint8_t    *pDst,
    size_t      maxDst
)
{
    size_t len = strlen(pAscii);
    if ((2U + (len * 2U)) > maxDst)
    {
        len = (maxDst - 2U) / 2U;
    }
    uint16_t total = (uint16_t)(2U + (len * 2U));
    pDst[0]        = (uint8_t)total;
    pDst[1]        = USB_DESC_TYPE_STRING;
    for (size_t i = 0U; i < len; ++i)
    {
        pDst[2U + (i * 2U)]      = (uint8_t)pAscii[i];
        pDst[2U + (i * 2U) + 1U] = 0x00U;
    }
    return total;
}

static void
s_formatUidSerial
(
    const vmxDeckSerialUsbDev_t *pDev,
    char                        *pOut,
    size_t                       outSize
)
{
    static const char hexDigits[] = "0123456789ABCDEF";
    uint32_t          uid[3]      = {0U, 0U, 0U};
    if (pDev->pcd.iface.pOps != NULL &&
        pDev->pcd.iface.pOps->getDeviceUid != NULL)
    {
        pDev->pcd.iface.pOps->getDeviceUid(pDev->pcd.iface.pCtx, uid);
    }

    uint32_t hi = uid[0] ^ (uid[2] << 16U) ^ (uid[2] >> 16U);
    uint32_t lo = uid[1] ^ uid[2];

    const char *pPrefix   = pDev->pSerialPrefix;
    size_t      prefixLen = strlen(pPrefix);
    if (outSize < (prefixLen + 13U))
    {
        if (outSize > 0U)
        {
            pOut[0] = '\0';
        }
        return;
    }

    memcpy(pOut, pPrefix, prefixLen);
    size_t pos = prefixLen;
    for (uint32_t i = 0U; i < 6U; ++i)
    {
        pOut[pos++] = hexDigits[(hi >> ((5U - i) * 4U)) & 0x0FU];
    }
    for (uint32_t i = 0U; i < 6U; ++i)
    {
        pOut[pos++] = hexDigits[(lo >> ((5U - i) * 4U)) & 0x0FU];
    }
    pOut[pos] = '\0';
}

static void
s_ep0SendNextChunk
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    uint16_t chunk = pDev->ep0Remain;
    if (chunk > USB_EP0_MAX_PKT)
    {
        chunk = USB_EP0_MAX_PKT;
    }

    const uint8_t *pChunk = &pDev->ep0Buf[pDev->ep0Offset];
    pDev->ep0Offset       = (uint16_t)(pDev->ep0Offset + chunk);
    pDev->ep0Remain       = (uint16_t)(pDev->ep0Remain - chunk);

    (void)pDev->pcd.iface.pOps->epTransmit(
        pDev->pcd.iface.pCtx, 0x00U, pChunk, chunk
    );
}

static void
s_ep0StartDataIn
(
    vmxDeckSerialUsbDev_t *pDev,
    const uint8_t         *pData,
    uint16_t               len,
    uint16_t               reqLen
)
{
    uint16_t toSend = (len < reqLen) ? len : reqLen;
    if (toSend > (uint16_t)sizeof(pDev->ep0Buf))
    {
        toSend = (uint16_t)sizeof(pDev->ep0Buf);
    }

    if (toSend > 0U && pData != pDev->ep0Buf)
    {
        memcpy(pDev->ep0Buf, pData, toSend);
    }

    pDev->ep0Offset    = 0U;
    pDev->ep0Remain    = toSend;
    pDev->bEp0NeedsZlp = (toSend > 0U) && (toSend < reqLen) &&
                         ((toSend % USB_EP0_MAX_PKT) == 0U);
    pDev->ep0State     = VMXDECK_USB_EP0_DATA_IN;

    s_ep0SendNextChunk(pDev);
}

static void
s_ep0SendStatusIn
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    pDev->ep0State = VMXDECK_USB_EP0_STATUS_IN;
    (void)pDev->pcd.iface.pOps->epTransmit(
        pDev->pcd.iface.pCtx, 0x00U, NULL, 0U
    );
}

static void
s_ep0Stall
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    pDev->ep0State = VMXDECK_USB_EP0_IDLE;
    pDev->pcd.iface.pOps->epSetStall(pDev->pcd.iface.pCtx, 0x80U);
    pDev->pcd.iface.pOps->epSetStall(pDev->pcd.iface.pCtx, 0x00U);
}

static void
s_releaseTxWaiterFromIsr
(
    vmxDeckSerialUsbDev_t *pDev
)
{
    bool bWasBusy     = pDev->bTxBusy;
    pDev->bTxBusy     = false;
    pDev->bTxNeedsZlp = false;
    if (bWasBusy && pDev->pTxDoneSem != NULL &&
        vmxDeckOsIsSchedulerRunning(&pDev->os))
    {
        vmxDeckOsSemGiveFromIsr(&pDev->os, pDev->pTxDoneSem);
    }
}

static void
s_postUsbEventFromIsr
(
    vmxDeckSerialUsbDev_t *pDev,
    uint32_t               eventBits
)
{
    pDev->usbEvents |= eventBits;
    if (pDev->pRxNotifyTask != NULL && vmxDeckOsIsSchedulerRunning(&pDev->os))
    {
        vmxDeckOsTaskNotifyGiveFromIsr(&pDev->os, pDev->pRxNotifyTask);
    }
}

static void
s_handleGetDescriptor
(
    vmxDeckSerialUsbDev_t *pDev,
    uint16_t               wValue,
    uint16_t               wLength
)
{
    uint8_t descType = (uint8_t)(wValue >> 8U);
    uint8_t descIdx  = (uint8_t)(wValue & 0xFFU);

    if (descType == USB_DESC_TYPE_DEVICE)
    {
        s_ep0StartDataIn(
            pDev, pDev->deviceDesc, (uint16_t)sizeof(pDev->deviceDesc), wLength
        );
        return;
    }
    if (descType == USB_DESC_TYPE_CONFIG)
    {
        s_ep0StartDataIn(
            pDev, configDesc, (uint16_t)sizeof(configDesc), wLength
        );
        return;
    }
    if (descType == USB_DESC_TYPE_STRING)
    {
        if (descIdx == 0U)
        {
            s_ep0StartDataIn(
                pDev, langIdDesc, (uint16_t)sizeof(langIdDesc), wLength
            );
            return;
        }
        if (descIdx == 1U)
        {
            uint16_t len = s_buildAsciiStringDesc(
                pDev->pManufacturer, pDev->ep0Buf, sizeof(pDev->ep0Buf)
            );
            s_ep0StartDataIn(pDev, pDev->ep0Buf, len, wLength);
            return;
        }
        if (descIdx == 2U)
        {
            uint16_t len = s_buildAsciiStringDesc(
                pDev->pProduct, pDev->ep0Buf, sizeof(pDev->ep0Buf)
            );
            s_ep0StartDataIn(pDev, pDev->ep0Buf, len, wLength);
            return;
        }
        if (descIdx == 3U)
        {
            char uid[VMXDECK_USB_SERIAL_PREFIX_MAX_LEN + 13U] = {0};
            s_formatUidSerial(pDev, uid, sizeof(uid));
            uint16_t len =
                s_buildAsciiStringDesc(uid, pDev->ep0Buf, sizeof(pDev->ep0Buf));
            s_ep0StartDataIn(pDev, pDev->ep0Buf, len, wLength);
            return;
        }
    }
    s_ep0Stall(pDev);
}

static void
s_handleStandardSetup
(
    vmxDeckSerialUsbDev_t *pDev,
    uint8_t                bmReqType,
    uint8_t                request,
    uint16_t               wValue,
    uint16_t               wIndex,
    uint16_t               wLength
)
{
    switch (request)
    {
        case USB_REQ_SET_ADDRESS:
            pDev->pcd.iface.pOps->setAddress(
                pDev->pcd.iface.pCtx, (uint8_t)(wValue & 0x7FU)
            );
            s_ep0SendStatusIn(pDev);
            return;

        case USB_REQ_GET_DESCRIPTOR:
            s_handleGetDescriptor(pDev, wValue, wLength);
            return;

        case USB_REQ_SET_CONFIGURATION:
            if ((wValue & 0xFFU) == 1U)
            {
                pDev->pcd.iface.pOps->epOpen(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_IN,
                    VMXDECK_USB_CDC_DATA_MAX_PKT, VMXDECK_USB_EP_TYPE_BULK
                );
                pDev->pcd.iface.pOps->epOpen(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_OUT,
                    VMXDECK_USB_CDC_DATA_MAX_PKT, VMXDECK_USB_EP_TYPE_BULK
                );
                pDev->pcd.iface.pOps->epOpen(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_CMD, USB_CDC_CMD_MAX_PKT,
                    VMXDECK_USB_EP_TYPE_INTR
                );
                (void)pDev->pcd.iface.pOps->epReceive(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_OUT, pDev->ep1OutBuf,
                    VMXDECK_USB_CDC_DATA_MAX_PKT
                );
                pDev->bUsbConfigured = true;
                pDev->bTxBusy        = false;
                pDev->bTxNeedsZlp    = false;
                s_ep0SendStatusIn(pDev);
                s_postUsbEventFromIsr(pDev, VMXDECK_USB_EVENT_CONFIGURED);
            }
            else if ((wValue & 0xFFU) == 0U)
            {
                pDev->bUsbConfigured = false;
                pDev->bUsbDtr        = false;
                pDev->pcd.iface.pOps->epFlush(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_IN
                );
                s_releaseTxWaiterFromIsr(pDev);
                pDev->pcd.iface.pOps->epClose(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_IN
                );
                pDev->pcd.iface.pOps->epClose(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_OUT
                );
                pDev->pcd.iface.pOps->epClose(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_CMD
                );
                s_ep0SendStatusIn(pDev);
                s_postUsbEventFromIsr(pDev, VMXDECK_USB_EVENT_DISCONNECTED);
            }
            else
            {
                s_ep0Stall(pDev);
            }
            return;

        case USB_REQ_GET_CONFIGURATION:
        {
            uint8_t cfg = pDev->bUsbConfigured ? 1U : 0U;
            s_ep0StartDataIn(pDev, &cfg, 1U, wLength);
            return;
        }

        case USB_REQ_GET_STATUS:
        {
            uint8_t status[2] = {0U, 0U};
            s_ep0StartDataIn(pDev, status, 2U, wLength);
            return;
        }

        case USB_REQ_CLEAR_FEATURE:
            if ((bmReqType & 0x1FU) == 0x02U && wValue == 0U)
            {
                pDev->pcd.iface.pOps->epClrStall(
                    pDev->pcd.iface.pCtx, (uint8_t)wIndex
                );
            }
            s_ep0SendStatusIn(pDev);
            return;

        case USB_REQ_SET_FEATURE: s_ep0SendStatusIn(pDev); return;

        case USB_REQ_GET_INTERFACE:
        {
            uint8_t alt = 0U;
            s_ep0StartDataIn(pDev, &alt, 1U, wLength);
            return;
        }

        case USB_REQ_SET_INTERFACE: s_ep0SendStatusIn(pDev); return;

        default: s_ep0Stall(pDev); return;
    }
}

static void
s_handleCdcClassSetup
(
    vmxDeckSerialUsbDev_t *pDev,
    uint8_t                request,
    uint16_t               wValue,
    uint16_t               wLength
)
{
    switch (request)
    {
        case CDC_REQ_SET_LINE_CODING:
            if (wLength == 7U)
            {
                pDev->ep0State = VMXDECK_USB_EP0_DATA_OUT_LINE_CODING;
                (void)pDev->pcd.iface.pOps->epReceive(
                    pDev->pcd.iface.pCtx, 0x00U, pDev->lineCodingRx, 7U
                );
            }
            else
            {
                s_ep0SendStatusIn(pDev);
            }
            return;

        case CDC_REQ_GET_LINE_CODING:
            s_ep0StartDataIn(pDev, pDev->lineCoding, 7U, wLength);
            return;

        case CDC_REQ_SET_CONTROL_LINE_STATE:
        {
            bool bPrevDtr = pDev->bUsbDtr;
            bool bNewDtr  = ((wValue & 0x01U) != 0U);
            pDev->bUsbDtr = bNewDtr;
            s_ep0SendStatusIn(pDev);
            if (bNewDtr && !bPrevDtr)
            {
                s_postUsbEventFromIsr(pDev, VMXDECK_USB_EVENT_DTR_ASSERTED);
            }
            else if (!bNewDtr && bPrevDtr)
            {
                pDev->pcd.iface.pOps->epFlush(
                    pDev->pcd.iface.pCtx, USB_EP_CDC_IN
                );
                s_releaseTxWaiterFromIsr(pDev);
                s_postUsbEventFromIsr(pDev, VMXDECK_USB_EVENT_DTR_DROPPED);
            }
            return;
        }

        case CDC_REQ_SEND_BREAK: s_ep0SendStatusIn(pDev); return;

        default: s_ep0Stall(pDev); return;
    }
}

static void
s_usbResetCb
(
    void *pCtx
)
{
    vmxDeckSerialUsbOnResetIsr((vmxDeckSerialUsbDev_t *)pCtx);
}

static void
s_usbDisconnectCb
(
    void *pCtx
)
{
    vmxDeckSerialUsbOnDisconnectIsr((vmxDeckSerialUsbDev_t *)pCtx);
}

static void
s_usbSuspendCb
(
    void *pCtx
)
{
    vmxDeckSerialUsbOnSuspendIsr((vmxDeckSerialUsbDev_t *)pCtx);
}

static void
s_usbSetupCb
(
    void         *pCtx,
    const uint8_t setup[8]
)
{
    vmxDeckSerialUsbOnSetupIsr((vmxDeckSerialUsbDev_t *)pCtx, setup);
}

static void
s_usbDataInCb
(
    void   *pCtx,
    uint8_t epNum
)
{
    vmxDeckSerialUsbOnDataInIsr((vmxDeckSerialUsbDev_t *)pCtx, epNum);
}

static void
s_usbDataOutCb
(
    void   *pCtx,
    uint8_t epNum
)
{
    vmxDeckSerialUsbOnDataOutIsr((vmxDeckSerialUsbDev_t *)pCtx, epNum);
}
