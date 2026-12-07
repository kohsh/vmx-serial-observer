/**
 * @file stm32_usb_pcd.c
 * @brief STM32F4 USB OTG FS PCD HAL implementation (opaque handle, zero globals).
 */
#include <vso/client_hal/usb_pcd.h>

#include <stm32f4xx_hal.h>

#include <stddef.h>
#include <string.h>

typedef struct stm32_usb_pcd
{
    PCD_HandleTypeDef        hpcd;
    vso_hal_usb_pcd_config_t cfg;
    bool                     started;
} stm32_usb_pcd_t;

_Static_assert(sizeof(stm32_usb_pcd_t) <= VSO_HAL_USB_PCD_STORAGE_SIZE,
               "VSO_HAL_USB_PCD_STORAGE_SIZE is too small");
_Static_assert(_Alignof(stm32_usb_pcd_t) <= 8u,
               "stm32_usb_pcd_t alignment exceeds storage alignment");
_Static_assert((offsetof(vso_hal_usb_pcd_obj_t, storage) % 8u) == 0u,
               "vso_hal_usb_pcd_obj_t.storage must be 8-byte aligned");

static uint8_t to_stm32_ep_type(vso_usb_ep_type_t ep_type)
{
    switch (ep_type)
    {
        case VSO_USB_EP_TYPE_CTRL: return EP_TYPE_CTRL;
        case VSO_USB_EP_TYPE_ISOC: return EP_TYPE_ISOC;
        case VSO_USB_EP_TYPE_BULK: return EP_TYPE_BULK;
        case VSO_USB_EP_TYPE_INTR: return EP_TYPE_INTR;
        default:                   return EP_TYPE_BULK;
    }
}

static bool stm32_usb_is_hw_present(void *ctx)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw == NULL || hw->cfg.usb != VSO_USB_OTG_FS)
    {
        return false;
    }

    /* Probe OTG_FS CID register (real STM32F4 returns 0x00001xxx; Renode returns 0 or 0x80000000). */
    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();
    uint32_t cid = USB_OTG_FS->CID;
    if (cid == 0u || (cid & 0xFFFF0000u) != 0u)
    {
        __HAL_RCC_USB_OTG_FS_CLK_DISABLE();
        return false;
    }
    return true;
}

static bool stm32_usb_start(void *ctx)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw == NULL || hw->cfg.usb != VSO_USB_OTG_FS)
    {
        return false;
    }

    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();
    if (!vso_hal_gpio_configure_af(&hw->cfg.pin_dm) || !vso_hal_gpio_configure_af(&hw->cfg.pin_dp))
    {
        return false;
    }

    HAL_NVIC_SetPriority(OTG_FS_IRQn, hw->cfg.irq_prio, 0u);
    HAL_NVIC_EnableIRQ(OTG_FS_IRQn);

    memset(&hw->hpcd, 0, sizeof(hw->hpcd));
    hw->hpcd.Instance                 = USB_OTG_FS;
    hw->hpcd.pData                    = hw;
    hw->hpcd.Init.dev_endpoints       = 4u;
    hw->hpcd.Init.speed               = PCD_SPEED_FULL;
    hw->hpcd.Init.dma_enable          = DISABLE;
    hw->hpcd.Init.phy_itface          = PCD_PHY_EMBEDDED;
    hw->hpcd.Init.Sof_enable          = DISABLE;
    hw->hpcd.Init.low_power_enable    = DISABLE;
    hw->hpcd.Init.lpm_enable          = DISABLE;
    hw->hpcd.Init.vbus_sensing_enable = DISABLE;
    hw->hpcd.Init.use_dedicated_ep1   = DISABLE;

    if (HAL_PCD_Init(&hw->hpcd) != HAL_OK)
    {
        return false;
    }

    /* Total OTG_FS FIFO RAM = 320 words (1280 bytes): 128 + 32 + 128 + 16 = 304 words. */
    (void)HAL_PCDEx_SetRxFiFo(&hw->hpcd, 0x80u);
    (void)HAL_PCDEx_SetTxFiFo(&hw->hpcd, 0u, 0x20u);
    (void)HAL_PCDEx_SetTxFiFo(&hw->hpcd, 1u, 0x80u);
    (void)HAL_PCDEx_SetTxFiFo(&hw->hpcd, 2u, 0x10u);

    if (HAL_PCD_Start(&hw->hpcd) != HAL_OK)
    {
        return false;
    }

    hw->started = true;
    return true;
}

static void stm32_usb_set_address(void *ctx, uint8_t address)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw != NULL)
    {
        (void)HAL_PCD_SetAddress(&hw->hpcd, address);
    }
}

static void stm32_usb_ep_open(void *ctx, uint8_t ep_addr, uint16_t max_pkt, vso_usb_ep_type_t ep_type)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw != NULL)
    {
        (void)HAL_PCD_EP_Open(&hw->hpcd, ep_addr, max_pkt, to_stm32_ep_type(ep_type));
    }
}

static void stm32_usb_ep_close(void *ctx, uint8_t ep_addr)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw != NULL)
    {
        (void)HAL_PCD_EP_Close(&hw->hpcd, ep_addr);
    }
}

static void stm32_usb_ep_flush(void *ctx, uint8_t ep_addr)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw != NULL)
    {
        (void)HAL_PCD_EP_Flush(&hw->hpcd, ep_addr);
    }
}

static void stm32_usb_ep_set_stall(void *ctx, uint8_t ep_addr)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw != NULL)
    {
        (void)HAL_PCD_EP_SetStall(&hw->hpcd, ep_addr);
    }
}

static void stm32_usb_ep_clr_stall(void *ctx, uint8_t ep_addr)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw != NULL)
    {
        (void)HAL_PCD_EP_ClrStall(&hw->hpcd, ep_addr);
    }
}

static bool stm32_usb_ep_transmit(void *ctx, uint8_t ep_addr, const uint8_t *buf, uint32_t len)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw == NULL)
    {
        return false;
    }
    return HAL_PCD_EP_Transmit(&hw->hpcd, ep_addr, (uint8_t *)(uintptr_t)buf, len) == HAL_OK;
}

static bool stm32_usb_ep_receive(void *ctx, uint8_t ep_addr, uint8_t *buf, uint32_t len)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw == NULL)
    {
        return false;
    }
    return HAL_PCD_EP_Receive(&hw->hpcd, ep_addr, buf, len) == HAL_OK;
}

static uint32_t stm32_usb_ep_get_rx_count(void *ctx, uint8_t ep_addr)
{
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)ctx;
    if (hw == NULL)
    {
        return 0u;
    }
    return HAL_PCD_EP_GetRxCount(&hw->hpcd, ep_addr);
}

static void stm32_usb_get_device_uid(void *ctx, uint32_t uid_out[3])
{
    (void)ctx;
    if (uid_out != NULL)
    {
        uid_out[0] = HAL_GetUIDw0();
        uid_out[1] = HAL_GetUIDw1();
        uid_out[2] = HAL_GetUIDw2();
    }
}

static const vso_hal_usb_pcd_ops_t kStm32UsbPcdOps = {
    .is_hw_present   = stm32_usb_is_hw_present,
    .start           = stm32_usb_start,
    .set_address     = stm32_usb_set_address,
    .ep_open         = stm32_usb_ep_open,
    .ep_close        = stm32_usb_ep_close,
    .ep_flush        = stm32_usb_ep_flush,
    .ep_set_stall    = stm32_usb_ep_set_stall,
    .ep_clr_stall    = stm32_usb_ep_clr_stall,
    .ep_transmit     = stm32_usb_ep_transmit,
    .ep_receive      = stm32_usb_ep_receive,
    .ep_get_rx_count = stm32_usb_ep_get_rx_count,
    .get_device_uid  = stm32_usb_get_device_uid
};

/* ==== STM32CubeF4 Weak PCD Callbacks (zero global refs via hpcd->pData) == */

void HAL_PCD_ResetCallback(PCD_HandleTypeDef *hpcd)
{
    stm32_usb_pcd_t *hw = (hpcd != NULL) ? (stm32_usb_pcd_t *)hpcd->pData : NULL;
    if (hw != NULL && hw->cfg.callbacks != NULL && hw->cfg.callbacks->on_reset != NULL)
    {
        hw->cfg.callbacks->on_reset(hw->cfg.cb_ctx);
    }
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *hpcd)
{
    stm32_usb_pcd_t *hw = (hpcd != NULL) ? (stm32_usb_pcd_t *)hpcd->pData : NULL;
    if (hw != NULL && hw->cfg.callbacks != NULL && hw->cfg.callbacks->on_disconnect != NULL)
    {
        hw->cfg.callbacks->on_disconnect(hw->cfg.cb_ctx);
    }
}

void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *hpcd)
{
    stm32_usb_pcd_t *hw = (hpcd != NULL) ? (stm32_usb_pcd_t *)hpcd->pData : NULL;
    if (hw != NULL && hw->cfg.callbacks != NULL && hw->cfg.callbacks->on_suspend != NULL)
    {
        hw->cfg.callbacks->on_suspend(hw->cfg.cb_ctx);
    }
}

void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *hpcd)
{
    stm32_usb_pcd_t *hw = (hpcd != NULL) ? (stm32_usb_pcd_t *)hpcd->pData : NULL;
    if (hw != NULL && hw->cfg.callbacks != NULL && hw->cfg.callbacks->on_setup != NULL)
    {
        hw->cfg.callbacks->on_setup(hw->cfg.cb_ctx, (const uint8_t *)hpcd->Setup);
    }
}

void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    stm32_usb_pcd_t *hw = (hpcd != NULL) ? (stm32_usb_pcd_t *)hpcd->pData : NULL;
    if (hw != NULL && hw->cfg.callbacks != NULL && hw->cfg.callbacks->on_data_in != NULL)
    {
        hw->cfg.callbacks->on_data_in(hw->cfg.cb_ctx, epnum);
    }
}

void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    stm32_usb_pcd_t *hw = (hpcd != NULL) ? (stm32_usb_pcd_t *)hpcd->pData : NULL;
    if (hw != NULL && hw->cfg.callbacks != NULL && hw->cfg.callbacks->on_data_out != NULL)
    {
        hw->cfg.callbacks->on_data_out(hw->cfg.cb_ctx, epnum);
    }
}

/* ==== Public API ========================================================= */

bool vso_hal_usb_pcd_create(
    vso_hal_usb_pcd_obj_t          *obj,
    const vso_hal_usb_pcd_config_t *cfg)
{
    if (obj == NULL || cfg == NULL || cfg->usb != VSO_USB_OTG_FS)
    {
        return false;
    }

    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)(void *)obj->storage;
    memset(hw, 0, sizeof(*hw));
    hw->cfg = *cfg;

    obj->iface.ops = &kStm32UsbPcdOps;
    obj->iface.ctx = hw;
    return true;
}

void vso_hal_usb_pcd_irq_handler(vso_hal_usb_pcd_obj_t *obj)
{
    if (obj == NULL || obj->iface.ctx == NULL)
    {
        return;
    }
    stm32_usb_pcd_t *hw = (stm32_usb_pcd_t *)obj->iface.ctx;
    if (hw->started)
    {
        HAL_PCD_IRQHandler(&hw->hpcd);
    }
}
