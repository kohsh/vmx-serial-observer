/**
 * @file usb_pcd.h
 * @brief Portable USB Peripheral Controller Driver (PCD) HAL interface and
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
 * @brief Opaque byte storage size for one concrete platform USB PCD instance.
 */
#define VMXDECK_HAL_USB_PCD_STORAGE_SIZE (1536U)

/* ==== Types =============================================================== */

/**
 * @brief Portable USB endpoint transfer types matching USB 2.0 `bmAttributes`
 *        values.
 */
typedef enum vmxDeckUsbEpType
{
    /** Control endpoint (EP0). */
    VMXDECK_USB_EP_TYPE_CTRL = 0U,
    /** Isochronous endpoint. */
    VMXDECK_USB_EP_TYPE_ISOC = 1U,
    /** Bulk data endpoint. */
    VMXDECK_USB_EP_TYPE_BULK = 2U,
    /** Interrupt notification endpoint. */
    VMXDECK_USB_EP_TYPE_INTR = 3U,
} vmxDeckUsbEpType_t;

/** @brief Event callback table dispatched from USB controller ISR context. */
typedef struct vmxDeckHalUsbPcdCallbacks
{
    void (*onReset)(void *pCtx);
    void (*onDisconnect)(void *pCtx);
    void (*onSuspend)(void *pCtx);
    void (*onSetup)(void *pCtx, const uint8_t setup[8]);
    void (*onDataIn)(void *pCtx, uint8_t epNum);
    void (*onDataOut)(void *pCtx, uint8_t epNum);
} vmxDeckHalUsbPcdCallbacks_t;

/**
 * @brief Operations table for a USB full-speed device peripheral controller.
 */
typedef struct vmxDeckHalUsbPcdOps
{
    bool (*isHwPresent)(void *pCtx);
    bool (*start)(void *pCtx);
    void (*setAddress)(void *pCtx, uint8_t address);
    void (*epOpen)(
        void              *pCtx,
        uint8_t            epAddr,
        uint16_t           maxPkt,
        vmxDeckUsbEpType_t epType
    );
    void (*epClose)(void *pCtx, uint8_t epAddr);
    void (*epFlush)(void *pCtx, uint8_t epAddr);
    void (*epSetStall)(void *pCtx, uint8_t epAddr);
    void (*epClrStall)(void *pCtx, uint8_t epAddr);
    bool (*epTransmit)(
        void          *pCtx,
        uint8_t        epAddr,
        const uint8_t *pBuf,
        uint32_t       len
    );
    bool (*epReceive)(void *pCtx, uint8_t epAddr, uint8_t *pBuf, uint32_t len);
    uint32_t (*epGetRxCount)(void *pCtx, uint8_t epAddr);
    void (*getDeviceUid)(void *pCtx, uint32_t uidOut[3]);
} vmxDeckHalUsbPcdOps_t;

/** @brief Bound USB PCD interface (vtable + backend context pointer). */
typedef struct vmxDeckHalUsbPcd
{
    /** Operations vtable. */
    const vmxDeckHalUsbPcdOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vmxDeckHalUsbPcd_t;

/**
 * @brief Caller-owned concrete USB PCD HAL object
 *        (interface + opaque storage).
 */
typedef struct vmxDeckHalUsbPcdObj
{
    /** Bound polymorphic interface. */
    vmxDeckHalUsbPcd_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VMXDECK_HAL_USB_PCD_STORAGE_SIZE];
} vmxDeckHalUsbPcdObj_t;

/** @brief Portable USB device controller identifiers. */
typedef enum vmxDeckUsbId
{
    VMXDECK_USB_OTG_FS = 0U,
} vmxDeckUsbId_t;

/**
 * @brief Platform-neutral configuration for a USB device controller instance.
 */
typedef struct vmxDeckHalUsbPcdConfig
{
    vmxDeckUsbId_t                     usb;
    vmxDeckGpioAfPin_t                 pinDm;
    vmxDeckGpioAfPin_t                 pinDp;
    uint32_t                           irqPrio;
    const vmxDeckHalUsbPcdCallbacks_t *pCallbacks;
    void                              *pCbCtx;
} vmxDeckHalUsbPcdConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory binding USB controller config inside @p pObj via
 *        `VMXDECK_HAL_BACKEND`.
 */
bool vmxDeckHalUsbPcdCreate(
    vmxDeckHalUsbPcdObj_t          *pObj,
    const vmxDeckHalUsbPcdConfig_t *pCfg
);

/** @brief Dispatches the USB controller interrupt for @p pObj. */
void vmxDeckHalUsbPcdIrqHandler(vmxDeckHalUsbPcdObj_t *pObj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_hal */
