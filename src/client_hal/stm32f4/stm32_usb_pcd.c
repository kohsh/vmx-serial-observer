/**
 * @file stm32_usb_pcd.c
 * @brief STM32F4 USB OTG FS PCD HAL implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_hal/usb_pcd.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32UsbPcd
{
    PCD_HandleTypeDef        hpcd;
    vmxDeckHalUsbPcdConfig_t cfg;
    bool                     bStarted;
} stm32UsbPcd_t;

_Static_assert(
    sizeof(stm32UsbPcd_t) <= VMXDECK_HAL_USB_PCD_STORAGE_SIZE,
    "VMXDECK_HAL_USB_PCD_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32UsbPcd_t) <= 8U,
    "stm32UsbPcd_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(vmxDeckHalUsbPcdObj_t, storage) % 8U) == 0U,
    "vmxDeckHalUsbPcdObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static uint8_t s_toStm32EpType(vmxDeckUsbEpType_t epType);
static bool    s_usbIsHwPresent(void *pCtx);
static bool    s_usbStart(void *pCtx);
static void    s_usbSetAddress(void *pCtx, uint8_t address);
static void    s_usbEpOpen(
    void              *pCtx,
    uint8_t            epAddr,
    uint16_t           maxPkt,
    vmxDeckUsbEpType_t epType
);
static void s_usbEpClose(void *pCtx, uint8_t epAddr);
static void s_usbEpFlush(void *pCtx, uint8_t epAddr);
static void s_usbEpSetStall(void *pCtx, uint8_t epAddr);
static void s_usbEpClrStall(void *pCtx, uint8_t epAddr);
static bool
s_usbEpTransmit(void *pCtx, uint8_t epAddr, const uint8_t *pBuf, uint32_t len);
static bool
s_usbEpReceive(void *pCtx, uint8_t epAddr, uint8_t *pBuf, uint32_t len);
static uint32_t s_usbEpGetRxCount(void *pCtx, uint8_t epAddr);
static void     s_usbGetDeviceUid(void *pCtx, uint32_t uidOut[3]);
static void     s_usbResetCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbDisconnectCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbSuspendCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbSetupStageCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbDataInStageCb(PCD_HandleTypeDef *pHpcd, uint8_t epNum);
static void     s_usbDataOutStageCb(PCD_HandleTypeDef *pHpcd, uint8_t epNum);

/* ==== Static Constants ==================================================== */

static const vmxDeckHalUsbPcdOps_t stm32UsbPcdOps = {
    .isHwPresent  = s_usbIsHwPresent,
    .start        = s_usbStart,
    .setAddress   = s_usbSetAddress,
    .epOpen       = s_usbEpOpen,
    .epClose      = s_usbEpClose,
    .epFlush      = s_usbEpFlush,
    .epSetStall   = s_usbEpSetStall,
    .epClrStall   = s_usbEpClrStall,
    .epTransmit   = s_usbEpTransmit,
    .epReceive    = s_usbEpReceive,
    .epGetRxCount = s_usbEpGetRxCount,
    .getDeviceUid = s_usbGetDeviceUid,
};

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckHalUsbPcdCreate
(
    vmxDeckHalUsbPcdObj_t          *pObj,
    const vmxDeckHalUsbPcdConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL || pCfg->usb != VMXDECK_USB_OTG_FS)
    {
        return false;
    }

    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->cfg = *pCfg;

    pObj->iface.pOps = &stm32UsbPcdOps;
    pObj->iface.pCtx = pHw;
    return true;
}

void
vmxDeckHalUsbPcdIrqHandler
(
    vmxDeckHalUsbPcdObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pObj->iface.pCtx;
    if (pHw->bStarted)
    {
        HAL_PCD_IRQHandler(&pHw->hpcd);
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_usbResetCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onReset != NULL)
    {
        pHw->cfg.pCallbacks->onReset(pHw->cfg.pCbCtx);
    }
}

static void
s_usbDisconnectCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onDisconnect != NULL)
    {
        pHw->cfg.pCallbacks->onDisconnect(pHw->cfg.pCbCtx);
    }
}

static void
s_usbSuspendCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onSuspend != NULL)
    {
        pHw->cfg.pCallbacks->onSuspend(pHw->cfg.pCbCtx);
    }
}

static void
s_usbSetupStageCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onSetup != NULL)
    {
        pHw->cfg.pCallbacks->onSetup(
            pHw->cfg.pCbCtx, (const uint8_t *)pHpcd->Setup
        );
    }
}

static void
s_usbDataInStageCb
(
    PCD_HandleTypeDef *pHpcd,
    uint8_t            epNum
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onDataIn != NULL)
    {
        pHw->cfg.pCallbacks->onDataIn(pHw->cfg.pCbCtx, epNum);
    }
}

static void
s_usbDataOutStageCb
(
    PCD_HandleTypeDef *pHpcd,
    uint8_t            epNum
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onDataOut != NULL)
    {
        pHw->cfg.pCallbacks->onDataOut(pHw->cfg.pCbCtx, epNum);
    }
}

static uint8_t
s_toStm32EpType
(
    vmxDeckUsbEpType_t epType
)
{
    switch (epType)
    {
        case VMXDECK_USB_EP_TYPE_CTRL: return EP_TYPE_CTRL;
        case VMXDECK_USB_EP_TYPE_ISOC: return EP_TYPE_ISOC;
        case VMXDECK_USB_EP_TYPE_BULK: return EP_TYPE_BULK;
        case VMXDECK_USB_EP_TYPE_INTR: return EP_TYPE_INTR;
        default: return EP_TYPE_BULK;
    }
}

static bool
s_usbIsHwPresent
(
    void *pCtx
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL || pHw->cfg.usb != VMXDECK_USB_OTG_FS)
    {
        return false;
    }

    /*
     * Probe OTG_FS CID register (real STM32F4 returns 0x00001xxx; Renode
     * returns 0 or 0x80000000).
     */
    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();
    uint32_t cid = USB_OTG_FS->CID;
    if (cid == 0U || (cid & 0xFFFF0000U) != 0U)
    {
        __HAL_RCC_USB_OTG_FS_CLK_DISABLE();
        return false;
    }
    return true;
}

static bool
s_usbStart
(
    void *pCtx
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL || pHw->cfg.usb != VMXDECK_USB_OTG_FS)
    {
        return false;
    }

    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();
    if (!vmxDeckHalGpioConfigureAf(&pHw->cfg.pinDm) ||
        !vmxDeckHalGpioConfigureAf(&pHw->cfg.pinDp))
    {
        return false;
    }

    HAL_NVIC_SetPriority(OTG_FS_IRQn, pHw->cfg.irqPrio, 0U);
    HAL_NVIC_EnableIRQ(OTG_FS_IRQn);

    memset(&pHw->hpcd, 0, sizeof(pHw->hpcd));
    pHw->hpcd.Instance                 = USB_OTG_FS;
    pHw->hpcd.pData                    = pHw;
    pHw->hpcd.Init.dev_endpoints       = 4U;
    pHw->hpcd.Init.speed               = PCD_SPEED_FULL;
    pHw->hpcd.Init.dma_enable          = DISABLE;
    pHw->hpcd.Init.phy_itface          = PCD_PHY_EMBEDDED;
    pHw->hpcd.Init.Sof_enable          = DISABLE;
    pHw->hpcd.Init.low_power_enable    = DISABLE;
    pHw->hpcd.Init.lpm_enable          = DISABLE;
    pHw->hpcd.Init.vbus_sensing_enable = DISABLE;
    pHw->hpcd.Init.use_dedicated_ep1   = DISABLE;

    if (HAL_PCD_Init(&pHw->hpcd) != HAL_OK)
    {
        return false;
    }

    if (HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_RESET_CB_ID, s_usbResetCb
        ) != HAL_OK ||
        HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_DISCONNECT_CB_ID, s_usbDisconnectCb
        ) != HAL_OK ||
        HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_SUSPEND_CB_ID, s_usbSuspendCb
        ) != HAL_OK ||
        HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_SETUPSTAGE_CB_ID, s_usbSetupStageCb
        ) != HAL_OK ||
        HAL_PCD_RegisterDataInStageCallback(&pHw->hpcd, s_usbDataInStageCb) !=
            HAL_OK ||
        HAL_PCD_RegisterDataOutStageCallback(&pHw->hpcd, s_usbDataOutStageCb) !=
            HAL_OK)
    {
        return false;
    }

    /*
     * Total OTG_FS FIFO RAM = 320 words (1280 bytes):
     * 128 + 32 + 128 + 16 = 304 words.
     */
    (void)HAL_PCDEx_SetRxFiFo(&pHw->hpcd, 0x80U);
    (void)HAL_PCDEx_SetTxFiFo(&pHw->hpcd, 0U, 0x20U);
    (void)HAL_PCDEx_SetTxFiFo(&pHw->hpcd, 1U, 0x80U);
    (void)HAL_PCDEx_SetTxFiFo(&pHw->hpcd, 2U, 0x10U);

    if (HAL_PCD_Start(&pHw->hpcd) != HAL_OK)
    {
        return false;
    }

    pHw->bStarted = true;
    return true;
}

static void
s_usbSetAddress
(
    void   *pCtx,
    uint8_t address
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_SetAddress(&pHw->hpcd, address);
    }
}

static void
s_usbEpOpen
(
    void              *pCtx,
    uint8_t            epAddr,
    uint16_t           maxPkt,
    vmxDeckUsbEpType_t epType
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_Open(
            &pHw->hpcd, epAddr, maxPkt, s_toStm32EpType(epType)
        );
    }
}

static void
s_usbEpClose
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_Close(&pHw->hpcd, epAddr);
    }
}

static void
s_usbEpFlush
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_Flush(&pHw->hpcd, epAddr);
    }
}

static void
s_usbEpSetStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_SetStall(&pHw->hpcd, epAddr);
    }
}

static void
s_usbEpClrStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_ClrStall(&pHw->hpcd, epAddr);
    }
}

static bool
s_usbEpTransmit
(
    void          *pCtx,
    uint8_t        epAddr,
    const uint8_t *pBuf,
    uint32_t       len
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    return HAL_PCD_EP_Transmit(
               &pHw->hpcd, epAddr, (uint8_t *)(uintptr_t)pBuf, len
           ) == HAL_OK;
}

static bool
s_usbEpReceive
(
    void    *pCtx,
    uint8_t  epAddr,
    uint8_t *pBuf,
    uint32_t len
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    return HAL_PCD_EP_Receive(&pHw->hpcd, epAddr, pBuf, len) == HAL_OK;
}

static uint32_t
s_usbEpGetRxCount
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return 0U;
    }
    return HAL_PCD_EP_GetRxCount(&pHw->hpcd, epAddr);
}

static void
s_usbGetDeviceUid
(
    void    *pCtx,
    uint32_t uidOut[3]
)
{
    (void)pCtx;
    if (uidOut != NULL)
    {
        uidOut[0] = HAL_GetUIDw0();
        uidOut[1] = HAL_GetUIDw1();
        uidOut[2] = HAL_GetUIDw2();
    }
}
