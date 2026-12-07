/**
 * @file serial_uart.c
 * @brief Portable SPSC ring-buffer RX + interrupt-driven TX UART driver (zero globals).
 */
#include <vso/drivers/serial_uart.h>

#include <string.h>

#define RX_RING_MASK       (VSO_UART_RX_RING_SIZE - 1u)
#define UART_POLL_TMO_MS   (250u)
#define UART_MUTEX_TMO_MS  (250u)
#define UART_TX_TMO_MS     (500u)

static void uart_rx_byte_cb(void *ctx, uint8_t byte)
{
    vso_serial_uart_on_rx_byte_isr((vso_serial_uart_dev_t *)ctx, byte);
}

static void uart_tx_empty_cb(void *ctx)
{
    vso_serial_uart_on_tx_empty_isr((vso_serial_uart_dev_t *)ctx);
}

bool vso_serial_uart_init(vso_serial_uart_dev_t *dev, const vso_serial_uart_config_t *cfg)
{
    if (dev == NULL || cfg == NULL)
    {
        return false;
    }

    memset(dev, 0, sizeof(*dev));

    if (cfg->uart.ops != NULL)
    {
        dev->uart.iface = cfg->uart;
    }
    else if (cfg->uart_cfg != NULL)
    {
        vso_hal_uart_config_t hw_cfg = *cfg->uart_cfg;
        hw_cfg.rx_byte_cb            = uart_rx_byte_cb;
        hw_cfg.tx_empty_cb           = uart_tx_empty_cb;
        hw_cfg.cb_ctx                = dev;
        if (!vso_hal_uart_create(&dev->uart, &hw_cfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    dev->os             = cfg->os;
    dev->tx_done_sem    = cfg->tx_done_sem;
    dev->tx_mutex       = cfg->tx_mutex;
    dev->rx_notify_task = cfg->rx_notify_task;
    dev->rx_wake_byte   = cfg->rx_wake_byte;

    if (dev->tx_done_sem == NULL &&
        dev->os.ops != NULL &&
        dev->os.ops->sem_create_binary != NULL)
    {
        dev->tx_done_sem = vso_os_sem_create_binary(&dev->os);
        if (dev->tx_done_sem == NULL)
        {
            return false;
        }
    }
    if (dev->tx_mutex == NULL &&
        dev->os.ops != NULL &&
        dev->os.ops->mutex_create != NULL)
    {
        dev->tx_mutex = vso_os_mutex_create(&dev->os);
        if (dev->tx_mutex == NULL)
        {
            return false;
        }
    }

    if (dev->uart.iface.ops->enable_rx_irq != NULL)
    {
        if (!dev->uart.iface.ops->enable_rx_irq(dev->uart.iface.ctx))
        {
            return false;
        }
    }

    dev->initialized = true;
    return true;
}

void vso_serial_uart_set_rx_task(vso_serial_uart_dev_t *dev, vso_os_task_t *rx_notify_task)
{
    if (dev == NULL)
    {
        return;
    }

    vso_os_enter_critical(&dev->os);
    dev->rx_notify_task = rx_notify_task;
    vso_os_exit_critical(&dev->os);
}

size_t vso_serial_uart_read(vso_serial_uart_dev_t *dev, uint8_t *dst, size_t max_len)
{
    if (dev == NULL || !dev->initialized || dst == NULL || max_len == 0u)
    {
        return 0u;
    }

    size_t   count = 0u;
    uint32_t tail  = dev->rx_tail;
    uint32_t head  = dev->rx_head;

    while (count < max_len && tail != head)
    {
        dst[count++] = dev->rx_ring[tail & RX_RING_MASK];
        tail++;
    }

    dev->rx_tail = tail;
    return count;
}

bool vso_serial_uart_write(vso_serial_uart_dev_t *dev, const uint8_t *data, size_t len)
{
    if (dev == NULL || !dev->initialized || data == NULL || len == 0u || len > VSO_UART_TX_BUF_SIZE)
    {
        return false;
    }

    if (!vso_os_is_scheduler_running(&dev->os) ||
        dev->tx_done_sem == NULL ||
        dev->uart.iface.ops->set_tx_irq == NULL)
    {
        if (dev->uart.iface.ops->transmit_blocking == NULL)
        {
            return false;
        }
        return dev->uart.iface.ops->transmit_blocking(dev->uart.iface.ctx, data, (uint16_t)len, UART_POLL_TMO_MS);
    }

    if (!vso_os_mutex_lock(&dev->os, dev->tx_mutex, UART_MUTEX_TMO_MS))
    {
        return false;
    }

    memcpy(dev->tx_buf, data, len);
    dev->tx_pos = 0u;
    dev->tx_len = (uint32_t)len;

    /* Ensure semaphore is clear before arming TXE interrupt. */
    (void)vso_os_sem_take(&dev->os, dev->tx_done_sem, 0u);
    dev->uart.iface.ops->set_tx_irq(dev->uart.iface.ctx, true);

    bool ok = vso_os_sem_take(&dev->os, dev->tx_done_sem, UART_TX_TMO_MS);
    if (!ok)
    {
        dev->uart.iface.ops->set_tx_irq(dev->uart.iface.ctx, false);
        dev->tx_len = 0u;
    }

    vso_os_mutex_unlock(&dev->os, dev->tx_mutex);
    return ok;
}

void vso_serial_uart_write_str(vso_serial_uart_dev_t *dev, const char *str)
{
    if (dev == NULL || !dev->initialized || str == NULL)
    {
        return;
    }

    size_t len = strlen(str);
    size_t off = 0u;
    while (off < len)
    {
        size_t chunk = len - off;
        if (chunk > VSO_UART_TX_BUF_SIZE)
        {
            chunk = VSO_UART_TX_BUF_SIZE;
        }
        (void)vso_serial_uart_write(dev, (const uint8_t *)&str[off], chunk);
        off += chunk;
    }
}

void vso_serial_uart_write_polling_str(vso_serial_uart_dev_t *dev, const char *str)
{
    if (dev == NULL || !dev->initialized || str == NULL ||
        dev->uart.iface.ops == NULL || dev->uart.iface.ops->transmit_blocking == NULL)
    {
        return;
    }

    size_t len = strlen(str);
    if (len > 0u)
    {
        (void)dev->uart.iface.ops->transmit_blocking(
            dev->uart.iface.ctx, (const uint8_t *)str, (uint16_t)len, 100u);
    }
}

void vso_serial_uart_on_rx_byte_isr(vso_serial_uart_dev_t *dev, uint8_t byte)
{
    if (dev == NULL || !dev->initialized)
    {
        return;
    }

    uint32_t head = dev->rx_head;
    if ((head - dev->rx_tail) < VSO_UART_RX_RING_SIZE)
    {
        dev->rx_ring[head & RX_RING_MASK] = byte;
        dev->rx_head = head + 1u;
    }

    /* Notify RX task on configured wake delimiter byte or every 64 bytes to batch wakeups. */
    if (dev->rx_notify_task != NULL &&
        (byte == dev->rx_wake_byte || ((dev->rx_head - dev->rx_tail) & 63u) == 0u))
    {
        vso_os_task_notify_give_from_isr(&dev->os, dev->rx_notify_task);
    }
}

void vso_serial_uart_on_tx_empty_isr(vso_serial_uart_dev_t *dev)
{
    if (dev == NULL || !dev->initialized || dev->uart.iface.ops == NULL)
    {
        return;
    }

    if (dev->tx_pos < dev->tx_len && dev->uart.iface.ops->write_byte_isr != NULL)
    {
        dev->uart.iface.ops->write_byte_isr(dev->uart.iface.ctx, dev->tx_buf[dev->tx_pos++]);
    }
    if (dev->tx_pos >= dev->tx_len)
    {
        if (dev->uart.iface.ops->set_tx_irq != NULL)
        {
            dev->uart.iface.ops->set_tx_irq(dev->uart.iface.ctx, false);
        }
        vso_os_sem_give_from_isr(&dev->os, dev->tx_done_sem);
    }
}

void vso_serial_uart_irq_handler(vso_serial_uart_dev_t *dev)
{
    if (dev != NULL)
    {
        vso_hal_uart_irq_handler(&dev->uart);
    }
}
