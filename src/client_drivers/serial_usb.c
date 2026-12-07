/**
 * @file serial_usb.c
 * @brief Portable zero-allocation USB 2.0 Full-Speed CDC-ACM driver (zero global state).
 */
#include <vso/drivers/serial_usb.h>

#include <string.h>

/* ==== Constants ========================================================== */

#define USB_RX_RING_MASK       (VSO_USB_RX_RING_SIZE - 1u)
#define USB_EP0_MAX_PKT        (64u)
#define USB_CDC_CMD_MAX_PKT    (8u)

#define USB_EP_CDC_OUT         (0x01u)
#define USB_EP_CDC_IN          (0x81u)
#define USB_EP_CDC_CMD         (0x82u)

/* USB 2.0 Standard Request Codes */
#define USB_REQ_GET_STATUS        (0x00u)
#define USB_REQ_CLEAR_FEATURE     (0x01u)
#define USB_REQ_SET_FEATURE       (0x03u)
#define USB_REQ_SET_ADDRESS       (0x05u)
#define USB_REQ_GET_DESCRIPTOR    (0x06u)
#define USB_REQ_GET_CONFIGURATION (0x08u)
#define USB_REQ_SET_CONFIGURATION (0x09u)
#define USB_REQ_GET_INTERFACE     (0x0Au)
#define USB_REQ_SET_INTERFACE     (0x0Bu)

/* USB Descriptor Types */
#define USB_DESC_TYPE_DEVICE      (0x01u)
#define USB_DESC_TYPE_CONFIG      (0x02u)
#define USB_DESC_TYPE_STRING      (0x03u)

/* USB CDC-ACM Class Request Codes */
#define CDC_REQ_SET_LINE_CODING        (0x20u)
#define CDC_REQ_GET_LINE_CODING        (0x21u)
#define CDC_REQ_SET_CONTROL_LINE_STATE (0x22u)
#define CDC_REQ_SEND_BREAK             (0x23u)

/* ==== Immutable USB 2.0 Full-Speed CDC-ACM Descriptors =================== */

static const uint8_t kDeviceDescTemplate[18] = {
    18u,                   /* bLength */
    USB_DESC_TYPE_DEVICE,  /* bDescriptorType */
    0x00u, 0x02u,          /* bcdUSB = 2.00 */
    0x02u,                 /* bDeviceClass = Communications (CDC) */
    0x02u,                 /* bDeviceSubClass = ACM */
    0x00u,                 /* bDeviceProtocol = None */
    USB_EP0_MAX_PKT,       /* bMaxPacketSize0 = 64 */
    0x00u, 0x00u,          /* idVendor  (patched from cfg->vid) */
    0x00u, 0x00u,          /* idProduct (patched from cfg->pid) */
    0x00u, 0x02u,          /* bcdDevice = 2.00 */
    1u,                    /* iManufacturer */
    2u,                    /* iProduct */
    3u,                    /* iSerialNumber */
    1u                     /* bNumConfigurations */
};

static const uint8_t kConfigDesc[67] = {
    /* Configuration Descriptor (9 bytes) */
    9u, USB_DESC_TYPE_CONFIG,
    67u, 0u,               /* wTotalLength = 67 */
    2u,                    /* bNumInterfaces = 2 (CDC Control + CDC Data) */
    1u,                    /* bConfigurationValue = 1 */
    0u,                    /* iConfiguration */
    0x80u,                 /* bmAttributes = Bus Powered */
    250u,                  /* bMaxPower = 500 mA */

    /* Interface 0: CDC Communications Class (9 bytes) */
    9u, 0x04u,
    0u,                    /* bInterfaceNumber = 0 */
    0u,                    /* bAlternateSetting = 0 */
    1u,                    /* bNumEndpoints = 1 */
    0x02u,                 /* bInterfaceClass = CDC */
    0x02u,                 /* bInterfaceSubClass = Abstract Control Model */
    0x01u,                 /* bInterfaceProtocol = Common AT commands */
    0u,                    /* iInterface */

    /* CDC Header Functional Descriptor (5 bytes) */
    5u, 0x24u, 0x00u, 0x10u, 0x01u,

    /* CDC Call Management Functional Descriptor (5 bytes) */
    5u, 0x24u, 0x01u, 0x00u, 1u,

    /* CDC ACM Functional Descriptor (4 bytes): Line Coding + Control Line State */
    4u, 0x24u, 0x02u, 0x02u,

    /* CDC Union Functional Descriptor (5 bytes): Master=0, Slave=1 */
    5u, 0x24u, 0x06u, 0u, 1u,

    /* Endpoint 2 IN: Interrupt Notification (7 bytes) */
    7u, 0x05u,
    USB_EP_CDC_CMD,        /* bEndpointAddress = 0x82 (EP2 IN) */
    0x03u,                 /* bmAttributes = Interrupt */
    USB_CDC_CMD_MAX_PKT, 0u,
    16u,                   /* bInterval = 16 ms */

    /* Interface 1: CDC Data Class (9 bytes) */
    9u, 0x04u,
    1u,                    /* bInterfaceNumber = 1 */
    0u,                    /* bAlternateSetting = 0 */
    2u,                    /* bNumEndpoints = 2 */
    0x0Au,                 /* bInterfaceClass = CDC Data */
    0x00u,                 /* bInterfaceSubClass */
    0x00u,                 /* bInterfaceProtocol */
    0u,                    /* iInterface */

    /* Endpoint 1 OUT: Bulk Data from Host (7 bytes) */
    7u, 0x05u,
    USB_EP_CDC_OUT,        /* bEndpointAddress = 0x01 (EP1 OUT) */
    0x02u,                 /* bmAttributes = Bulk */
    VSO_USB_CDC_DATA_MAX_PKT, 0u,
    0u,

    /* Endpoint 1 IN: Bulk Data to Host (7 bytes) */
    7u, 0x05u,
    USB_EP_CDC_IN,         /* bEndpointAddress = 0x81 (EP1 IN) */
    0x02u,                 /* bmAttributes = Bulk */
    VSO_USB_CDC_DATA_MAX_PKT, 0u,
    0u
};

static const uint8_t kLangIdDesc[4] = {
    4u, USB_DESC_TYPE_STRING, 0x09u, 0x04u /* English (US) */
};

static const uint8_t kDefaultLineCoding[7] = {
    0x00u, 0xC2u, 0x01u, 0x00u, /* 115200 LE */
    0x00u,                      /* 1 stop bit */
    0x00u,                      /* No parity */
    0x08u                       /* 8 data bits */
};

/* ==== Internal Helpers =================================================== */

static uint16_t build_ascii_string_desc(const char *ascii, uint8_t *dst, size_t max_dst)
{
    size_t len = strlen(ascii);
    if ((2u + len * 2u) > max_dst)
    {
        len = (max_dst - 2u) / 2u;
    }
    uint16_t total = (uint16_t)(2u + len * 2u);
    dst[0] = (uint8_t)total;
    dst[1] = USB_DESC_TYPE_STRING;
    for (size_t i = 0u; i < len; ++i)
    {
        dst[2u + i * 2u]      = (uint8_t)ascii[i];
        dst[2u + i * 2u + 1u] = 0x00u;
    }
    return total;
}

static void format_uid_serial(const vso_serial_usb_dev_t *dev, char *out, size_t out_size)
{
    static const char kHex[] = "0123456789ABCDEF";
    uint32_t uid[3] = { 0u, 0u, 0u };
    if (dev->pcd.iface.ops != NULL && dev->pcd.iface.ops->get_device_uid != NULL)
    {
        dev->pcd.iface.ops->get_device_uid(dev->pcd.iface.ctx, uid);
    }

    uint32_t hi = uid[0] ^ (uid[2] << 16) ^ (uid[2] >> 16);
    uint32_t lo = uid[1] ^ uid[2];

    const char *prefix     = (dev->serial_prefix != NULL) ? dev->serial_prefix : "VSO";
    size_t      prefix_len = strlen(prefix);
    if (out_size < (prefix_len + 14u))
    {
        if (out_size > 0u)
        {
            out[0] = '\0';
        }
        return;
    }

    memcpy(out, prefix, prefix_len);
    size_t pos = prefix_len;
    out[pos++] = '-';
    for (int i = 0; i < 6; ++i)
    {
        out[pos++] = kHex[(hi >> ((5 - i) * 4)) & 0x0Fu];
    }
    for (int i = 0; i < 6; ++i)
    {
        out[pos++] = kHex[(lo >> ((5 - i) * 4)) & 0x0Fu];
    }
    out[pos] = '\0';
}

static void ep0_send_next_chunk(vso_serial_usb_dev_t *dev)
{
    uint16_t chunk = dev->ep0_remain;
    if (chunk > USB_EP0_MAX_PKT)
    {
        chunk = USB_EP0_MAX_PKT;
    }

    const uint8_t *ptr = &dev->ep0_buf[dev->ep0_offset];
    dev->ep0_offset    = (uint16_t)(dev->ep0_offset + chunk);
    dev->ep0_remain    = (uint16_t)(dev->ep0_remain - chunk);

    (void)dev->pcd.iface.ops->ep_transmit(dev->pcd.iface.ctx, 0x00u, ptr, chunk);
}

static void ep0_start_data_in(
    vso_serial_usb_dev_t *dev,
    const uint8_t        *data,
    uint16_t              len,
    uint16_t              req_len)
{
    uint16_t to_send = (len < req_len) ? len : req_len;
    if (to_send > (uint16_t)sizeof(dev->ep0_buf))
    {
        to_send = (uint16_t)sizeof(dev->ep0_buf);
    }

    if (to_send > 0u && data != dev->ep0_buf)
    {
        memcpy(dev->ep0_buf, data, to_send);
    }

    dev->ep0_offset    = 0u;
    dev->ep0_remain    = to_send;
    dev->ep0_needs_zlp = (to_send > 0u) && (to_send < req_len) && ((to_send % USB_EP0_MAX_PKT) == 0u);
    dev->ep0_state     = VSO_USB_EP0_DATA_IN;

    ep0_send_next_chunk(dev);
}

static void ep0_send_status_in(vso_serial_usb_dev_t *dev)
{
    dev->ep0_state = VSO_USB_EP0_STATUS_IN;
    (void)dev->pcd.iface.ops->ep_transmit(dev->pcd.iface.ctx, 0x00u, NULL, 0u);
}

static void ep0_stall(vso_serial_usb_dev_t *dev)
{
    dev->ep0_state = VSO_USB_EP0_IDLE;
    dev->pcd.iface.ops->ep_set_stall(dev->pcd.iface.ctx, 0x80u);
    dev->pcd.iface.ops->ep_set_stall(dev->pcd.iface.ctx, 0x00u);
}

static void release_tx_waiter_from_isr(vso_serial_usb_dev_t *dev)
{
    bool was_busy     = dev->tx_busy;
    dev->tx_busy      = false;
    dev->tx_needs_zlp = false;
    if (was_busy && dev->tx_done_sem != NULL && vso_os_is_scheduler_running(&dev->os))
    {
        vso_os_sem_give_from_isr(&dev->os, dev->tx_done_sem);
    }
}

static void post_usb_event_from_isr(vso_serial_usb_dev_t *dev, uint32_t event_bits)
{
    dev->usb_events |= event_bits;
    if (dev->rx_notify_task != NULL && vso_os_is_scheduler_running(&dev->os))
    {
        vso_os_task_notify_give_from_isr(&dev->os, dev->rx_notify_task);
    }
}

/* ==== ISR Event Hooks ==================================================== */

void vso_serial_usb_on_reset_isr(vso_serial_usb_dev_t *dev)
{
    if (dev == NULL || dev->pcd.iface.ops == NULL)
    {
        return;
    }

    bool was_active     = dev->usb_configured || dev->usb_dtr;
    dev->usb_configured = false;
    dev->usb_dtr        = false;
    dev->ep0_state      = VSO_USB_EP0_IDLE;
    dev->pcd.iface.ops->ep_flush(dev->pcd.iface.ctx, USB_EP_CDC_IN);
    release_tx_waiter_from_isr(dev);
    if (was_active)
    {
        post_usb_event_from_isr(dev, VSO_USB_EVENT_DISCONNECTED);
    }

    dev->pcd.iface.ops->ep_open(dev->pcd.iface.ctx, 0x00u, USB_EP0_MAX_PKT, VSO_USB_EP_TYPE_CTRL);
    dev->pcd.iface.ops->ep_open(dev->pcd.iface.ctx, 0x80u, USB_EP0_MAX_PKT, VSO_USB_EP_TYPE_CTRL);
}

void vso_serial_usb_on_disconnect_isr(vso_serial_usb_dev_t *dev)
{
    if (dev == NULL || dev->pcd.iface.ops == NULL)
    {
        return;
    }

    dev->usb_configured = false;
    dev->usb_dtr        = false;
    dev->pcd.iface.ops->ep_flush(dev->pcd.iface.ctx, USB_EP_CDC_IN);
    release_tx_waiter_from_isr(dev);
    post_usb_event_from_isr(dev, VSO_USB_EVENT_DISCONNECTED);
}

void vso_serial_usb_on_suspend_isr(vso_serial_usb_dev_t *dev)
{
    if (dev == NULL || dev->pcd.iface.ops == NULL)
    {
        return;
    }

    bool was_active     = dev->usb_configured || dev->usb_dtr;
    dev->usb_configured = false;
    dev->usb_dtr        = false;
    dev->pcd.iface.ops->ep_flush(dev->pcd.iface.ctx, USB_EP_CDC_IN);
    release_tx_waiter_from_isr(dev);
    if (was_active)
    {
        post_usb_event_from_isr(dev, VSO_USB_EVENT_DISCONNECTED);
    }
}

void vso_serial_usb_on_setup_isr(vso_serial_usb_dev_t *dev, const uint8_t setup[8])
{
    if (dev == NULL || dev->pcd.iface.ops == NULL || setup == NULL)
    {
        return;
    }

    uint8_t  bmReqType = setup[0];
    uint8_t  bRequest  = setup[1];
    uint16_t wValue    = (uint16_t)((uint16_t)setup[2] | ((uint16_t)setup[3] << 8));
    uint16_t wIndex    = (uint16_t)((uint16_t)setup[4] | ((uint16_t)setup[5] << 8));
    uint16_t wLength   = (uint16_t)((uint16_t)setup[6] | ((uint16_t)setup[7] << 8));
    uint8_t  reqType   = bmReqType & 0x60u;

    /* ---- Standard USB 2.0 Requests ---- */
    if (reqType == 0x00u)
    {
        switch (bRequest)
        {
            case USB_REQ_SET_ADDRESS:
                dev->pcd.iface.ops->set_address(dev->pcd.iface.ctx, (uint8_t)(wValue & 0x7Fu));
                ep0_send_status_in(dev);
                return;

            case USB_REQ_GET_DESCRIPTOR:
            {
                uint8_t descType = (uint8_t)(wValue >> 8);
                uint8_t descIdx  = (uint8_t)(wValue & 0xFFu);

                if (descType == USB_DESC_TYPE_DEVICE)
                {
                    ep0_start_data_in(dev, dev->device_desc, (uint16_t)sizeof(dev->device_desc), wLength);
                    return;
                }
                if (descType == USB_DESC_TYPE_CONFIG)
                {
                    ep0_start_data_in(dev, kConfigDesc, (uint16_t)sizeof(kConfigDesc), wLength);
                    return;
                }
                if (descType == USB_DESC_TYPE_STRING)
                {
                    if (descIdx == 0u)
                    {
                        ep0_start_data_in(dev, kLangIdDesc, (uint16_t)sizeof(kLangIdDesc), wLength);
                        return;
                    }
                    if (descIdx == 1u)
                    {
                        uint16_t n = build_ascii_string_desc(dev->manufacturer, dev->ep0_buf, sizeof(dev->ep0_buf));
                        ep0_start_data_in(dev, dev->ep0_buf, n, wLength);
                        return;
                    }
                    if (descIdx == 2u)
                    {
                        uint16_t n = build_ascii_string_desc(dev->product, dev->ep0_buf, sizeof(dev->ep0_buf));
                        ep0_start_data_in(dev, dev->ep0_buf, n, wLength);
                        return;
                    }
                    if (descIdx == 3u)
                    {
                        char uid[32];
                        format_uid_serial(dev, uid, sizeof(uid));
                        uint16_t n = build_ascii_string_desc(uid, dev->ep0_buf, sizeof(dev->ep0_buf));
                        ep0_start_data_in(dev, dev->ep0_buf, n, wLength);
                        return;
                    }
                }
                ep0_stall(dev);
                return;
            }

            case USB_REQ_SET_CONFIGURATION:
                if ((wValue & 0xFFu) == 1u)
                {
                    dev->pcd.iface.ops->ep_open(dev->pcd.iface.ctx, USB_EP_CDC_IN,  VSO_USB_CDC_DATA_MAX_PKT, VSO_USB_EP_TYPE_BULK);
                    dev->pcd.iface.ops->ep_open(dev->pcd.iface.ctx, USB_EP_CDC_OUT, VSO_USB_CDC_DATA_MAX_PKT, VSO_USB_EP_TYPE_BULK);
                    dev->pcd.iface.ops->ep_open(dev->pcd.iface.ctx, USB_EP_CDC_CMD, USB_CDC_CMD_MAX_PKT,      VSO_USB_EP_TYPE_INTR);
                    (void)dev->pcd.iface.ops->ep_receive(dev->pcd.iface.ctx, USB_EP_CDC_OUT, dev->ep1_out_buf, VSO_USB_CDC_DATA_MAX_PKT);
                    dev->usb_configured = true;
                    dev->tx_busy        = false;
                    dev->tx_needs_zlp   = false;
                    ep0_send_status_in(dev);
                    post_usb_event_from_isr(dev, VSO_USB_EVENT_CONFIGURED);
                }
                else if ((wValue & 0xFFu) == 0u)
                {
                    dev->usb_configured = false;
                    dev->usb_dtr        = false;
                    dev->pcd.iface.ops->ep_flush(dev->pcd.iface.ctx, USB_EP_CDC_IN);
                    release_tx_waiter_from_isr(dev);
                    dev->pcd.iface.ops->ep_close(dev->pcd.iface.ctx, USB_EP_CDC_IN);
                    dev->pcd.iface.ops->ep_close(dev->pcd.iface.ctx, USB_EP_CDC_OUT);
                    dev->pcd.iface.ops->ep_close(dev->pcd.iface.ctx, USB_EP_CDC_CMD);
                    ep0_send_status_in(dev);
                    post_usb_event_from_isr(dev, VSO_USB_EVENT_DISCONNECTED);
                }
                else
                {
                    ep0_stall(dev);
                }
                return;

            case USB_REQ_GET_CONFIGURATION:
            {
                uint8_t cfg = dev->usb_configured ? 1u : 0u;
                ep0_start_data_in(dev, &cfg, 1u, wLength);
                return;
            }

            case USB_REQ_GET_STATUS:
            {
                uint8_t st[2] = { 0u, 0u };
                ep0_start_data_in(dev, st, 2u, wLength);
                return;
            }

            case USB_REQ_CLEAR_FEATURE:
                if ((bmReqType & 0x1Fu) == 0x02u && wValue == 0u)
                {
                    dev->pcd.iface.ops->ep_clr_stall(dev->pcd.iface.ctx, (uint8_t)wIndex);
                }
                ep0_send_status_in(dev);
                return;

            case USB_REQ_SET_FEATURE:
                ep0_send_status_in(dev);
                return;

            case USB_REQ_GET_INTERFACE:
            {
                uint8_t alt = 0u;
                ep0_start_data_in(dev, &alt, 1u, wLength);
                return;
            }

            case USB_REQ_SET_INTERFACE:
                ep0_send_status_in(dev);
                return;

            default:
                ep0_stall(dev);
                return;
        }
    }

    /* ---- CDC-ACM Class Requests ---- */
    if (reqType == 0x20u)
    {
        switch (bRequest)
        {
            case CDC_REQ_SET_LINE_CODING:
                if (wLength == 7u)
                {
                    dev->ep0_state = VSO_USB_EP0_DATA_OUT_LINE_CODING;
                    (void)dev->pcd.iface.ops->ep_receive(dev->pcd.iface.ctx, 0x00u, dev->line_coding_rx, 7u);
                }
                else
                {
                    ep0_send_status_in(dev);
                }
                return;

            case CDC_REQ_GET_LINE_CODING:
                ep0_start_data_in(dev, dev->line_coding, 7u, wLength);
                return;

            case CDC_REQ_SET_CONTROL_LINE_STATE:
            {
                bool prev_dtr = dev->usb_dtr;
                bool new_dtr  = ((wValue & 0x01u) != 0u);
                dev->usb_dtr  = new_dtr;
                ep0_send_status_in(dev);
                if (new_dtr && !prev_dtr)
                {
                    post_usb_event_from_isr(dev, VSO_USB_EVENT_DTR_ASSERTED);
                }
                else if (!new_dtr && prev_dtr)
                {
                    dev->pcd.iface.ops->ep_flush(dev->pcd.iface.ctx, USB_EP_CDC_IN);
                    release_tx_waiter_from_isr(dev);
                    post_usb_event_from_isr(dev, VSO_USB_EVENT_DTR_DROPPED);
                }
                return;
            }

            case CDC_REQ_SEND_BREAK:
                ep0_send_status_in(dev);
                return;

            default:
                ep0_stall(dev);
                return;
        }
    }

    ep0_stall(dev);
}

void vso_serial_usb_on_data_in_isr(vso_serial_usb_dev_t *dev, uint8_t epnum)
{
    if (dev == NULL || dev->pcd.iface.ops == NULL)
    {
        return;
    }

    if (epnum == 0u)
    {
        if (dev->ep0_state == VSO_USB_EP0_DATA_IN)
        {
            if (dev->ep0_remain > 0u)
            {
                ep0_send_next_chunk(dev);
            }
            else if (dev->ep0_needs_zlp)
            {
                dev->ep0_needs_zlp = false;
                (void)dev->pcd.iface.ops->ep_transmit(dev->pcd.iface.ctx, 0x00u, NULL, 0u);
            }
            else
            {
                dev->ep0_state = VSO_USB_EP0_STATUS_OUT;
                (void)dev->pcd.iface.ops->ep_receive(dev->pcd.iface.ctx, 0x00u, NULL, 0u);
            }
        }
        else if (dev->ep0_state == VSO_USB_EP0_STATUS_IN)
        {
            dev->ep0_state = VSO_USB_EP0_IDLE;
        }
        return;
    }

    if (epnum == (USB_EP_CDC_IN & 0x0Fu))
    {
        if (dev->tx_needs_zlp)
        {
            dev->tx_needs_zlp = false;
            (void)dev->pcd.iface.ops->ep_transmit(dev->pcd.iface.ctx, USB_EP_CDC_IN, NULL, 0u);
            return;
        }
        release_tx_waiter_from_isr(dev);
    }
}

void vso_serial_usb_on_data_out_isr(vso_serial_usb_dev_t *dev, uint8_t epnum)
{
    if (dev == NULL || dev->pcd.iface.ops == NULL)
    {
        return;
    }

    if (epnum == 0u)
    {
        if (dev->ep0_state == VSO_USB_EP0_DATA_OUT_LINE_CODING)
        {
            memcpy(dev->line_coding, dev->line_coding_rx, 7u);
            ep0_send_status_in(dev);
        }
        else
        {
            dev->ep0_state = VSO_USB_EP0_IDLE;
        }
        return;
    }

    if (epnum == (USB_EP_CDC_OUT & 0x0Fu))
    {
        uint32_t rxCount  = dev->pcd.iface.ops->ep_get_rx_count(dev->pcd.iface.ctx, USB_EP_CDC_OUT);
        if (rxCount > VSO_USB_CDC_DATA_MAX_PKT)
        {
            rxCount = VSO_USB_CDC_DATA_MAX_PKT;
        }
        for (uint32_t i = 0u; i < rxCount; ++i)
        {
            uint8_t  b    = dev->ep1_out_buf[i];
            uint32_t head = dev->rx_head;
            if ((head - dev->rx_tail) < VSO_USB_RX_RING_SIZE)
            {
                dev->rx_ring[head & USB_RX_RING_MASK] = b;
                dev->rx_head = head + 1u;
            }
        }

        /* Re-arm Bulk OUT immediately to keep USB throughput high. */
        (void)dev->pcd.iface.ops->ep_receive(dev->pcd.iface.ctx, USB_EP_CDC_OUT, dev->ep1_out_buf, VSO_USB_CDC_DATA_MAX_PKT);

        if (dev->rx_notify_task != NULL && rxCount > 0u)
        {
            vso_os_task_notify_give_from_isr(&dev->os, dev->rx_notify_task);
        }
    }
}

static void usb_reset_cb(void *ctx)
{
    vso_serial_usb_on_reset_isr((vso_serial_usb_dev_t *)ctx);
}

static void usb_disconnect_cb(void *ctx)
{
    vso_serial_usb_on_disconnect_isr((vso_serial_usb_dev_t *)ctx);
}

static void usb_suspend_cb(void *ctx)
{
    vso_serial_usb_on_suspend_isr((vso_serial_usb_dev_t *)ctx);
}

static void usb_setup_cb(void *ctx, const uint8_t setup[8])
{
    vso_serial_usb_on_setup_isr((vso_serial_usb_dev_t *)ctx, setup);
}

static void usb_data_in_cb(void *ctx, uint8_t epnum)
{
    vso_serial_usb_on_data_in_isr((vso_serial_usb_dev_t *)ctx, epnum);
}

static void usb_data_out_cb(void *ctx, uint8_t epnum)
{
    vso_serial_usb_on_data_out_isr((vso_serial_usb_dev_t *)ctx, epnum);
}

static const vso_hal_usb_pcd_callbacks_t kUsbPcdCallbacks = {
    .on_reset      = usb_reset_cb,
    .on_disconnect = usb_disconnect_cb,
    .on_suspend    = usb_suspend_cb,
    .on_setup      = usb_setup_cb,
    .on_data_in    = usb_data_in_cb,
    .on_data_out   = usb_data_out_cb
};

void vso_serial_usb_irq_handler(vso_serial_usb_dev_t *dev)
{
    if (dev != NULL)
    {
        vso_hal_usb_pcd_irq_handler(&dev->pcd);
    }
}

/* ==== Public API ========================================================= */

bool vso_serial_usb_init(vso_serial_usb_dev_t *dev, const vso_serial_usb_config_t *cfg)
{
    if (dev == NULL || cfg == NULL)
    {
        return false;
    }

    memset(dev, 0, sizeof(*dev));

    if (cfg->pcd.ops != NULL)
    {
        dev->pcd.iface = cfg->pcd;
    }
    else if (cfg->pcd_cfg != NULL)
    {
        vso_hal_usb_pcd_config_t hw_cfg = *cfg->pcd_cfg;
        hw_cfg.callbacks                = &kUsbPcdCallbacks;
        hw_cfg.cb_ctx                   = dev;
        if (!vso_hal_usb_pcd_create(&dev->pcd, &hw_cfg))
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
    memcpy(dev->device_desc, kDeviceDescTemplate, sizeof(dev->device_desc));
    dev->device_desc[8]  = (uint8_t)(cfg->vid & 0xFFu);
    dev->device_desc[9]  = (uint8_t)((cfg->vid >> 8) & 0xFFu);
    dev->device_desc[10] = (uint8_t)(cfg->pid & 0xFFu);
    dev->device_desc[11] = (uint8_t)((cfg->pid >> 8) & 0xFFu);
    dev->manufacturer    = (cfg->manufacturer != NULL) ? cfg->manufacturer : "VMX Serial Observer";
    dev->product         = (cfg->product != NULL) ? cfg->product : "VSO Audio Controller";
    dev->serial_prefix   = (cfg->serial_prefix != NULL) ? cfg->serial_prefix : "VSO";
    memcpy(dev->line_coding, kDefaultLineCoding, sizeof(kDefaultLineCoding));

    if (dev->pcd.iface.ops->is_hw_present == NULL || !dev->pcd.iface.ops->is_hw_present(dev->pcd.iface.ctx))
    {
        dev->usb_present = false;
        return false;
    }
    dev->usb_present = true;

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

    if (dev->pcd.iface.ops->start == NULL || !dev->pcd.iface.ops->start(dev->pcd.iface.ctx))
    {
        return false;
    }

    return true;
}

void vso_serial_usb_set_rx_task(vso_serial_usb_dev_t *dev, vso_os_task_t *rx_notify_task)
{
    if (dev == NULL)
    {
        return;
    }

    vso_os_enter_critical(&dev->os);
    dev->rx_notify_task = rx_notify_task;
    vso_os_exit_critical(&dev->os);
}

bool vso_serial_usb_is_present(const vso_serial_usb_dev_t *dev)
{
    return (dev != NULL) && dev->usb_present;
}

bool vso_serial_usb_is_ready(const vso_serial_usb_dev_t *dev)
{
    return (dev != NULL) && dev->usb_present && dev->usb_configured;
}

bool vso_serial_usb_is_dtr_active(const vso_serial_usb_dev_t *dev)
{
    return (dev != NULL) && dev->usb_present && dev->usb_configured && dev->usb_dtr;
}

uint32_t vso_serial_usb_take_events(vso_serial_usb_dev_t *dev)
{
    if (dev == NULL)
    {
        return 0u;
    }

    vso_os_enter_critical(&dev->os);
    uint32_t ev     = dev->usb_events;
    dev->usb_events = 0u;
    vso_os_exit_critical(&dev->os);
    return ev;
}

size_t vso_serial_usb_read(vso_serial_usb_dev_t *dev, uint8_t *dst, size_t max_len)
{
    if (dev == NULL || dst == NULL || max_len == 0u)
    {
        return 0u;
    }

    size_t   count = 0u;
    uint32_t tail  = dev->rx_tail;
    uint32_t head  = dev->rx_head;

    while (count < max_len && tail != head)
    {
        dst[count++] = dev->rx_ring[tail & USB_RX_RING_MASK];
        tail++;
    }

    dev->rx_tail = tail;
    return count;
}

bool vso_serial_usb_write(vso_serial_usb_dev_t *dev, const uint8_t *data, size_t len)
{
    if (!vso_serial_usb_is_ready(dev) || data == NULL || len == 0u || len > VSO_USB_TX_BUF_SIZE)
    {
        return false;
    }

    if (!vso_os_is_scheduler_running(&dev->os))
    {
        return false;
    }

    if (!vso_os_mutex_lock(&dev->os, dev->tx_mutex, 50u))
    {
        return false;
    }

    if (!vso_serial_usb_is_ready(dev))
    {
        vso_os_mutex_unlock(&dev->os, dev->tx_mutex);
        return false;
    }

    /* If a previous packet is still waiting in EP1 IN, wait briefly for it to drain. */
    if (dev->tx_busy)
    {
        if (!vso_os_sem_take(&dev->os, dev->tx_done_sem, 50u) || dev->tx_busy)
        {
            vso_os_mutex_unlock(&dev->os, dev->tx_mutex);
            return false;
        }
    }

    memcpy(dev->tx_buf, data, len);
    dev->tx_needs_zlp = ((len % VSO_USB_CDC_DATA_MAX_PKT) == 0u);
    dev->tx_busy      = true;

    (void)vso_os_sem_take(&dev->os, dev->tx_done_sem, 0u);
    if (!dev->pcd.iface.ops->ep_transmit(dev->pcd.iface.ctx, USB_EP_CDC_IN, dev->tx_buf, (uint32_t)len))
    {
        dev->tx_busy      = false;
        dev->tx_needs_zlp = false;
        vso_os_mutex_unlock(&dev->os, dev->tx_mutex);
        return false;
    }

    bool ok = vso_os_sem_take(&dev->os, dev->tx_done_sem, 50u);
    vso_os_mutex_unlock(&dev->os, dev->tx_mutex);
    return ok;
}
