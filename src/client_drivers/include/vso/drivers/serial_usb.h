/**
 * @file serial_usb.h
 * @brief Portable zero-allocation USB 2.0 Full-Speed CDC-ACM (Virtual COM Port) driver.
 *
 * Implements USB EP0 enumeration, CDC-ACM class requests (including DTR lifecycle
 * detection), lock-free Bulk OUT RX ring buffer, and Bulk IN framing with 64-byte ZLP
 * termination. Operates strictly on a caller-owned `vso_serial_usb_dev_t` instance
 * passed by pointer, interacting with USB controller silicon via @ref vso_client_hal and OS
 * primitives via @ref vso_client_os.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <vso/client_hal/usb_pcd.h>
#include <vso/client_os/os.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief USB CDC RX ring-buffer capacity in bytes (power of two). */
#define VSO_USB_RX_RING_SIZE       (2048u)

/** @brief USB CDC TX staging buffer capacity in bytes. */
#define VSO_USB_TX_BUF_SIZE        (320u)

/** @brief USB 2.0 Full-Speed Bulk CDC data packet size. */
#define VSO_USB_CDC_DATA_MAX_PKT   (64u)

/** @name USB CDC Lifecycle Event Flags
 * Bitmask flags returned by `vso_serial_usb_take_events()`.
 * @{ */
#define VSO_USB_EVENT_CONFIGURED    ((uint32_t)(1u << 0)) /**< Host completed USB SetConfiguration(1). */
#define VSO_USB_EVENT_DISCONNECTED  ((uint32_t)(1u << 1)) /**< USB reset, unconfigured, suspended, or unplugged. */
#define VSO_USB_EVENT_DTR_ASSERTED  ((uint32_t)(1u << 2)) /**< Host asserted CDC DTR (opened Virtual COM Port). */
#define VSO_USB_EVENT_DTR_DROPPED   ((uint32_t)(1u << 3)) /**< Host deasserted CDC DTR (closed port or terminated). */
/** @} */

/** @brief Internal EP0 control-transfer state machine phases. */
typedef enum vso_usb_ep0_state
{
    VSO_USB_EP0_IDLE = 0,
    VSO_USB_EP0_DATA_IN,
    VSO_USB_EP0_DATA_OUT_LINE_CODING,
    VSO_USB_EP0_STATUS_IN,
    VSO_USB_EP0_STATUS_OUT
} vso_usb_ep0_state_t;

/** @brief Configuration passed to `vso_serial_usb_init()`. */
typedef struct vso_serial_usb_config
{
    const vso_hal_usb_pcd_config_t *pcd_cfg;        /**< Hardware USB PCD config (used when `pcd.ops == NULL`). */
    vso_hal_usb_pcd_t               pcd;            /**< Optional pre-bound USB PCD interface (for host mocks). */
    vso_os_t                        os;             /**< OS sync/critical-section/notification handle. */
    vso_os_sem_t                   *tx_done_sem;    /**< Optional pre-created binary semaphore (NULL -> created via OS). */
    vso_os_mutex_t                 *tx_mutex;       /**< Optional pre-created mutex (NULL -> created via OS). */
    vso_os_task_t                  *rx_notify_task; /**< Optional opaque task handle notified on RX and link events. */
    uint16_t                        vid;            /**< USB Vendor ID (`idVendor` in device descriptor). */
    uint16_t                        pid;            /**< USB Product ID (`idProduct` in device descriptor). */
    const char                     *manufacturer;   /**< USB iManufacturer string (NULL -> "VMX Serial Observer"). */
    const char                     *product;        /**< USB iProduct string (NULL -> "VSO Audio Controller"). */
    const char                     *serial_prefix;  /**< 3-char UID serial prefix (NULL -> "VSO"). */
} vso_serial_usb_config_t;

/** @brief Per-instance USB CDC-ACM device owning its USB PCD HAL object. */
typedef struct vso_serial_usb_dev
{
    vso_hal_usb_pcd_obj_t pcd; /**< Owned USB PCD HAL object. */
    vso_os_t              os;
    vso_os_sem_t       *tx_done_sem;
    vso_os_mutex_t     *tx_mutex;
    vso_os_task_t      *rx_notify_task;
    uint8_t             device_desc[18];
    const char         *manufacturer;
    const char         *product;
    const char         *serial_prefix;

    volatile bool       usb_present;
    volatile bool       usb_configured;
    volatile bool       usb_dtr;
    volatile uint32_t   usb_events;

    vso_usb_ep0_state_t ep0_state;
    uint8_t             ep0_buf[128];
    uint16_t            ep0_offset;
    uint16_t            ep0_remain;
    bool                ep0_needs_zlp;

    uint8_t             line_coding[7];
    uint8_t             line_coding_rx[8];

    uint8_t             ep1_out_buf[VSO_USB_CDC_DATA_MAX_PKT];
    uint8_t             rx_ring[VSO_USB_RX_RING_SIZE];
    volatile uint32_t   rx_head;
    volatile uint32_t   rx_tail;

    uint8_t             tx_buf[VSO_USB_TX_BUF_SIZE];
    volatile bool       tx_busy;
    volatile bool       tx_needs_zlp;
} vso_serial_usb_dev_t;

/**
 * @brief Probes USB PCD silicon presence, initializes device state, and starts USB pull-up.
 * @param dev USB CDC device instance pointer.
 * @param cfg PCD HAL, OS, RTOS handles, and string descriptor configuration.
 * @return true if USB silicon is present and started cleanly.
 */
bool vso_serial_usb_init(vso_serial_usb_dev_t *dev, const vso_serial_usb_config_t *cfg);

/** @brief Updates the opaque task handle notified upon incoming USB CDC RX bytes or link events. */
void vso_serial_usb_set_rx_task(vso_serial_usb_dev_t *dev, vso_os_task_t *rx_notify_task);

/** @brief Returns true when USB device hardware is present (false on emulators lacking USB silicon). */
bool vso_serial_usb_is_present(const vso_serial_usb_dev_t *dev);

/** @brief Returns true once the USB host has enumerated and configured the CDC interface. */
bool vso_serial_usb_is_ready(const vso_serial_usb_dev_t *dev);

/** @brief Returns true when the host has both configured the CDC interface and asserted DTR. */
bool vso_serial_usb_is_dtr_active(const vso_serial_usb_dev_t *dev);

/** @brief Atomically reads and clears latched `VSO_USB_EVENT_*` lifecycle flags. */
uint32_t vso_serial_usb_take_events(vso_serial_usb_dev_t *dev);

/** @brief Non-blocking read of up to @p max_len bytes from the USB CDC RX ring buffer. */
size_t vso_serial_usb_read(vso_serial_usb_dev_t *dev, uint8_t *dst, size_t max_len);

/** @brief Thread-safe blocking USB Bulk IN write of one encoded frame (with automatic ZLP). */
bool vso_serial_usb_write(vso_serial_usb_dev_t *dev, const uint8_t *data, size_t len);

/** @name USB PCD ISR Event Hooks
 * Invoked by the platform USB PCD HAL with the corresponding `vso_serial_usb_dev_t *` instance.
 * @{ */
void vso_serial_usb_on_reset_isr(vso_serial_usb_dev_t *dev);
void vso_serial_usb_on_disconnect_isr(vso_serial_usb_dev_t *dev);
void vso_serial_usb_on_suspend_isr(vso_serial_usb_dev_t *dev);
void vso_serial_usb_on_setup_isr(vso_serial_usb_dev_t *dev, const uint8_t setup[8]);
void vso_serial_usb_on_data_in_isr(vso_serial_usb_dev_t *dev, uint8_t epnum);
void vso_serial_usb_on_data_out_isr(vso_serial_usb_dev_t *dev, uint8_t epnum);

/** @brief Dispatches the owned USB hardware interrupt for @p dev. */
void vso_serial_usb_irq_handler(vso_serial_usb_dev_t *dev);
/** @} */

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
