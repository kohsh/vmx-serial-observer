/**
 * @file serial_uart.h
 * @brief Portable lock-free SPSC ring-buffer RX and interrupt-driven TX UART driver.
 *
 * Operates strictly on a caller-owned `vso_serial_uart_dev_t` instance passed by pointer
 * and accesses UART registers via @ref vso_client_hal and OS primitives via @ref vso_client_os.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <vso/client_hal/uart.h>
#include <vso/client_os/os.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief RX ring-buffer capacity in bytes (must be a power of two). */
#define VSO_UART_RX_RING_SIZE  (2048u)

/** @brief TX staging buffer capacity in bytes. */
#define VSO_UART_TX_BUF_SIZE   (320u)

/** @brief Configuration passed to `vso_serial_uart_init()`. */
typedef struct vso_serial_uart_config
{
    const vso_hal_uart_config_t *uart_cfg;       /**< Hardware UART config (used when `uart.ops == NULL`). */
    vso_hal_uart_t               uart;           /**< Optional pre-bound UART interface (for host mocks). */
    vso_os_t                     os;             /**< OS sync/critical-section handle. */
    vso_os_sem_t                *tx_done_sem;    /**< Optional pre-created binary semaphore (NULL -> created via OS). */
    vso_os_mutex_t              *tx_mutex;       /**< Optional pre-created mutex (NULL -> created via OS). */
    vso_os_task_t               *rx_notify_task; /**< Optional opaque task handle notified on RX wake bytes. */
    uint8_t                      rx_wake_byte;   /**< Delimiter byte triggering immediate RX task notification. */
} vso_serial_uart_config_t;

/** @brief Per-instance UART serial device owning its UART HAL object. */
typedef struct vso_serial_uart_dev
{
    vso_hal_uart_obj_t uart; /**< Owned UART HAL object. */
    vso_os_t           os;
    vso_os_sem_t     *tx_done_sem;
    vso_os_mutex_t   *tx_mutex;
    vso_os_task_t    *rx_notify_task;
    uint8_t           rx_wake_byte;

    uint8_t           rx_ring[VSO_UART_RX_RING_SIZE];
    volatile uint32_t rx_head;
    volatile uint32_t rx_tail;

    uint8_t           tx_buf[VSO_UART_TX_BUF_SIZE];
    volatile uint32_t tx_pos;
    volatile uint32_t tx_len;
    bool              initialized;
} vso_serial_uart_dev_t;

/**
 * @brief Initializes a UART serial device instance and enables hardware RX interrupts.
 * @param dev UART device instance pointer.
 * @param cfg UART HAL, OS, and RTOS handle bindings.
 * @return true on success.
 */
bool vso_serial_uart_init(vso_serial_uart_dev_t *dev, const vso_serial_uart_config_t *cfg);

/** @brief Registers or updates the opaque task handle notified when RX data arrives. */
void vso_serial_uart_set_rx_task(vso_serial_uart_dev_t *dev, vso_os_task_t *rx_notify_task);

/**
 * @brief Reads up to @p max_len bytes from the lock-free RX ring buffer.
 * @return Number of bytes copied into @p dst.
 */
size_t vso_serial_uart_read(vso_serial_uart_dev_t *dev, uint8_t *dst, size_t max_len);

/**
 * @brief Transmits a complete buffer over UART (interrupt-driven when scheduler is running, polling otherwise).
 * @return true if the entire buffer was transmitted.
 */
bool vso_serial_uart_write(vso_serial_uart_dev_t *dev, const uint8_t *data, size_t len);

/**
 * @brief Transmits a NUL-terminated debug log string over UART in chunks (thread-safe).
 */
void vso_serial_uart_write_str(vso_serial_uart_dev_t *dev, const char *str);

/**
 * @brief Transmits a NUL-terminated string using blocking polling TX (safe in fatal fault handlers).
 */
void vso_serial_uart_write_polling_str(vso_serial_uart_dev_t *dev, const char *str);

/** @brief ISR hook invoked by the UART HAL when one RX byte has been received. */
void vso_serial_uart_on_rx_byte_isr(vso_serial_uart_dev_t *dev, uint8_t byte);

/** @brief ISR hook invoked by the UART HAL when the TX data register is empty (TXE). */
void vso_serial_uart_on_tx_empty_isr(vso_serial_uart_dev_t *dev);

/** @brief Dispatches the owned UART hardware interrupt for @p dev. */
void vso_serial_uart_irq_handler(vso_serial_uart_dev_t *dev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
