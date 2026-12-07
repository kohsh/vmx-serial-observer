/**
 * @file serial_usb.h
 * @brief Portable zero-allocation USB 2.0 Full-Speed CDC-ACM (Virtual COM Port)
 *        driver.
 *
 * Implements USB EP0 enumeration, CDC-ACM class requests (including DTR
 * lifecycle detection), lock-free Bulk OUT RX ring buffer, and Bulk IN framing
 * with 64-byte ZLP termination. Operates strictly on a caller-owned
 * `vsoSerialUsbDev_t` instance passed by pointer, interacting with USB
 * controller silicon via @ref vso_client_hal and OS primitives via
 * @ref vso_client_os.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/client_hal/usb_pcd.h>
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

/** @brief USB CDC RX ring-buffer capacity in bytes (power of two). */
#define VSO_USB_RX_RING_SIZE (2048U)

/** @brief USB CDC TX staging buffer capacity in bytes. */
#define VSO_USB_TX_BUF_SIZE (320U)

/** @brief USB 2.0 Full-Speed Bulk CDC data packet size. */
#define VSO_USB_CDC_DATA_MAX_PKT (64U)

/** @name USB CDC Lifecycle Event Flags
 * Bitmask flags returned by `vsoSerialUsbTakeEvents()`.
 * @{ */
/** @brief Host completed USB SetConfiguration(1). */
#define VSO_USB_EVENT_CONFIGURED ((uint32_t)(1U << 0U))
/** @brief USB reset, unconfigured, suspended, or unplugged. */
#define VSO_USB_EVENT_DISCONNECTED ((uint32_t)(1U << 1U))
/** @brief Host asserted CDC DTR (opened Virtual COM Port). */
#define VSO_USB_EVENT_DTR_ASSERTED ((uint32_t)(1U << 2U))
/** @brief Host deasserted CDC DTR (closed port or terminated). */
#define VSO_USB_EVENT_DTR_DROPPED ((uint32_t)(1U << 3U))
/** @} */

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

/** @brief Internal EP0 control-transfer state machine phases. */
typedef enum vsoUsbEp0State
{
    VSO_USB_EP0_IDLE = 0,
    VSO_USB_EP0_DATA_IN,
    VSO_USB_EP0_DATA_OUT_LINE_CODING,
    VSO_USB_EP0_STATUS_IN,
    VSO_USB_EP0_STATUS_OUT,
} vsoUsbEp0State_t;

/** @brief Configuration passed to `vsoSerialUsbInit()`. */
typedef struct vsoSerialUsbConfig
{
    /** @brief Hardware USB PCD config (used when `pcd.pOps == NULL`). */
    const vsoHalUsbPcdConfig_t *pPcdCfg;
    /** @brief Optional pre-bound USB PCD interface (for host mocks). */
    vsoHalUsbPcd_t pcd;
    /** @brief OS sync/critical-section/notification handle. */
    vsoOs_t os;
    /**
     * @brief Optional pre-created binary semaphore (NULL -> created via OS).
     */
    vsoOsSem_t *pTxDoneSem;
    /** @brief Optional pre-created mutex (NULL -> created via OS). */
    vsoOsMutex_t *pTxMutex;
    /**
     * @brief Optional opaque task handle notified on RX and link events.
     */
    vsoOsTask_t *pRxNotifyTask;
    /** @brief USB Vendor ID (`idVendor` in device descriptor). */
    uint16_t vid;
    /** @brief USB Product ID (`idProduct` in device descriptor). */
    uint16_t pid;
    /** @brief USB iManufacturer string (NULL -> "VMX Serial Observer"). */
    const char *pManufacturer;
    /** @brief USB iProduct string (NULL -> "VSO Audio Controller"). */
    const char *pProduct;
    /** @brief 3-char UID serial prefix (NULL -> "VSO"). */
    const char *pSerialPrefix;
} vsoSerialUsbConfig_t;

/** @brief Per-instance USB CDC-ACM device owning its USB PCD HAL object. */
typedef struct vsoSerialUsbDev
{
    /** @brief Owned USB PCD HAL object. */
    vsoHalUsbPcdObj_t pcd;
    vsoOs_t           os;
    vsoOsSem_t       *pTxDoneSem;
    vsoOsMutex_t     *pTxMutex;
    vsoOsTask_t      *pRxNotifyTask;
    uint8_t           deviceDesc[18];
    const char       *pManufacturer;
    const char       *pProduct;
    const char       *pSerialPrefix;

    volatile bool     bUsbPresent;
    volatile bool     bUsbConfigured;
    volatile bool     bUsbDtr;
    volatile uint32_t usbEvents;

    vsoUsbEp0State_t ep0State;
    uint8_t          ep0Buf[128];
    uint16_t         ep0Offset;
    uint16_t         ep0Remain;
    bool             bEp0NeedsZlp;

    uint8_t lineCoding[7];
    uint8_t lineCodingRx[8];

    uint8_t           ep1OutBuf[VSO_USB_CDC_DATA_MAX_PKT];
    uint8_t           rxRing[VSO_USB_RX_RING_SIZE];
    volatile uint32_t rxHead;
    volatile uint32_t rxTail;

    uint8_t       txBuf[VSO_USB_TX_BUF_SIZE];
    volatile bool bTxBusy;
    volatile bool bTxNeedsZlp;
} vsoSerialUsbDev_t;

/* ========================================================================== */
/* Public Function Declarations                                               */
/* ========================================================================== */

/**
 * @brief Probes USB PCD silicon presence, initializes device state, and starts
 *        USB pull-up.
 * @param pDev USB CDC device instance pointer.
 * @param pCfg PCD HAL, OS, RTOS handles, and string descriptor configuration.
 * @return true if USB silicon is present and started cleanly.
 */
bool vsoSerialUsbInit(vsoSerialUsbDev_t          *pDev,
                      const vsoSerialUsbConfig_t *pCfg);

/**
 * @brief Updates the opaque task handle notified upon incoming USB CDC RX bytes
 *        or link events.
 */
void vsoSerialUsbSetRxTask(vsoSerialUsbDev_t *pDev, vsoOsTask_t *pRxNotifyTask);

/**
 * @brief Returns true when USB device hardware is present (false on emulators
 *        lacking USB silicon).
 */
bool vsoSerialUsbIsPresent(const vsoSerialUsbDev_t *pDev);

/**
 * @brief Returns true once the USB host has enumerated and configured the CDC
 *        interface.
 */
bool vsoSerialUsbIsReady(const vsoSerialUsbDev_t *pDev);

/**
 * @brief Returns true when the host has both configured the CDC interface and
 *        asserted DTR.
 */
bool vsoSerialUsbIsDtrActive(const vsoSerialUsbDev_t *pDev);

/**
 * @brief Atomically reads and clears latched `VSO_USB_EVENT_*` lifecycle flags.
 */
uint32_t vsoSerialUsbTakeEvents(vsoSerialUsbDev_t *pDev);

/**
 * @brief Non-blocking read of up to @p maxLen bytes from the USB CDC RX ring
 *        buffer.
 */
size_t vsoSerialUsbRead(vsoSerialUsbDev_t *pDev, uint8_t *pDst, size_t maxLen);

/**
 * @brief Thread-safe blocking USB Bulk IN write of one encoded frame (with
 *        automatic ZLP).
 */
bool vsoSerialUsbWrite(vsoSerialUsbDev_t *pDev, const uint8_t *pData,
                       size_t len);

/** @name USB PCD ISR Event Hooks
 * Invoked by the platform USB PCD HAL with the corresponding
 * `vsoSerialUsbDev_t *` instance.
 * @{ */
void vsoSerialUsbOnResetIsr(vsoSerialUsbDev_t *pDev);
void vsoSerialUsbOnDisconnectIsr(vsoSerialUsbDev_t *pDev);
void vsoSerialUsbOnSuspendIsr(vsoSerialUsbDev_t *pDev);
void vsoSerialUsbOnSetupIsr(vsoSerialUsbDev_t *pDev, const uint8_t setup[8]);
void vsoSerialUsbOnDataInIsr(vsoSerialUsbDev_t *pDev, uint8_t epNum);
void vsoSerialUsbOnDataOutIsr(vsoSerialUsbDev_t *pDev, uint8_t epNum);

/** @brief Dispatches the owned USB hardware interrupt for @p pDev. */
void vsoSerialUsbIrqHandler(vsoSerialUsbDev_t *pDev);
/** @} */

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
