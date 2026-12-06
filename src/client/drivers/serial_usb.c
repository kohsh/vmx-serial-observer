/**
 * @file serial_usb.c
 * @brief Zero-allocation STM32F411CE USB OTG FS CDC-ACM (Virtual COM Port) driver.
 */
#include "serial_usb.h"
#include "board_pinout.h"

#include <vso/wire_protocol/vmx_serial_if.h>

#include <semphr.h>

#include <string.h>

/* ==== Constants ========================================================== */

#define USB_RX_RING_SIZE       (2048u)
#define USB_RX_RING_MASK       (USB_RX_RING_SIZE - 1u)
#define USB_TX_BUF_SIZE        (VSO_MAX_ENCODED_FRAME_SIZE)

#define USB_EP0_MAX_PKT        (64u)
#define USB_CDC_DATA_MAX_PKT   (64u)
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

/* ==== USB 2.0 Full-Speed CDC-ACM Descriptors ============================= */

static const uint8_t kDeviceDesc[18] = {
    18u,                   /* bLength */
    USB_DESC_TYPE_DEVICE,  /* bDescriptorType */
    0x00u, 0x02u,          /* bcdUSB = 2.00 */
    0x02u,                 /* bDeviceClass = Communications (CDC) */
    0x02u,                 /* bDeviceSubClass = ACM */
    0x00u,                 /* bDeviceProtocol = None */
    USB_EP0_MAX_PKT,       /* bMaxPacketSize0 = 64 */
    0x83u, 0x04u,          /* idVendor = 0x0483 (STMicroelectronics) */
    0x40u, 0x57u,          /* idProduct = 0x5740 (STM32 Virtual COM Port) */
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
    USB_CDC_DATA_MAX_PKT, 0u,
    0u,

    /* Endpoint 1 IN: Bulk Data to Host (7 bytes) */
    7u, 0x05u,
    USB_EP_CDC_IN,         /* bEndpointAddress = 0x81 (EP1 IN) */
    0x02u,                 /* bmAttributes = Bulk */
    USB_CDC_DATA_MAX_PKT, 0u,
    0u
};

static const uint8_t kLangIdDesc[4] = {
    4u, USB_DESC_TYPE_STRING, 0x09u, 0x04u /* English (US) */
};

/* ==== Driver State ======================================================= */

typedef enum ep0_state
{
    EP0_IDLE = 0,
    EP0_DATA_IN,
    EP0_DATA_OUT_LINE_CODING,
    EP0_STATUS_IN,
    EP0_STATUS_OUT
} ep0_state_t;

PCD_HandleTypeDef g_vsoPcd = { 0 };

static volatile bool     s_usbPresent    = false;
static volatile bool     s_usbConfigured = false;
static volatile bool     s_usbDtr        = false;
static volatile uint32_t s_usbEvents     = 0u;

static ep0_state_t       s_ep0State      = EP0_IDLE;
static uint8_t           s_ep0Buf[128];
static uint16_t          s_ep0Offset     = 0u;
static uint16_t          s_ep0Remain     = 0u;
static bool              s_ep0NeedsZlp   = false;

/* Default CDC Line Coding: 115200 baud, 1 stop bit, no parity, 8 data bits */
static uint8_t           s_lineCoding[7] = {
    0x00u, 0xC2u, 0x01u, 0x00u, /* 115200 LE */
    0x00u,                      /* 1 stop bit */
    0x00u,                      /* No parity */
    0x08u                       /* 8 data bits */
};
static uint8_t           s_lineCodingRx[8];

static uint8_t           s_ep1OutBuf[USB_CDC_DATA_MAX_PKT];
static uint8_t           s_rxRing[USB_RX_RING_SIZE];
static volatile uint32_t s_rxHead        = 0u;
static volatile uint32_t s_rxTail        = 0u;

static uint8_t           s_txBuf[USB_TX_BUF_SIZE];
static volatile bool     s_txBusy        = false;
static volatile bool     s_txNeedsZlp    = false;

static TaskHandle_t      s_rxTask        = NULL;
static SemaphoreHandle_t s_txDone        = NULL;
static SemaphoreHandle_t s_txMutex       = NULL;

/* ==== Helpers ============================================================ */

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

static void format_uid_serial(char *out, size_t out_size)
{
    static const char kHex[] = "0123456789ABCDEF";
    /* Deterministic 48-bit tag derived from the 96-bit STM32 unique device ID. */
    uint32_t w0 = HAL_GetUIDw0();
    uint32_t w1 = HAL_GetUIDw1();
    uint32_t w2 = HAL_GetUIDw2();
    uint32_t hi = w0 ^ (w2 << 16) ^ (w2 >> 16);
    uint32_t lo = w1 ^ w2;

    if (out_size < 17u)
    {
        if (out_size > 0u)
        {
            out[0] = '\0';
        }
        return;
    }

    out[0] = 'V';
    out[1] = 'S';
    out[2] = 'O';
    out[3] = '-';
    for (int i = 0; i < 6; ++i)
    {
        out[4 + i] = kHex[(hi >> ((5 - i) * 4)) & 0x0Fu];
    }
    for (int i = 0; i < 6; ++i)
    {
        out[10 + i] = kHex[(lo >> ((5 - i) * 4)) & 0x0Fu];
    }
    out[16] = '\0';
}

static void ep0_send_next_chunk(PCD_HandleTypeDef *hpcd)
{
    uint16_t chunk = s_ep0Remain;
    if (chunk > USB_EP0_MAX_PKT)
    {
        chunk = USB_EP0_MAX_PKT;
    }

    uint8_t *ptr = &s_ep0Buf[s_ep0Offset];
    s_ep0Offset  = (uint16_t)(s_ep0Offset + chunk);
    s_ep0Remain  = (uint16_t)(s_ep0Remain - chunk);

    (void)HAL_PCD_EP_Transmit(hpcd, 0x00u, ptr, chunk);
}

static void ep0_start_data_in(
    PCD_HandleTypeDef *hpcd,
    const uint8_t     *data,
    uint16_t           len,
    uint16_t           req_len)
{
    uint16_t to_send = (len < req_len) ? len : req_len;
    if (to_send > sizeof(s_ep0Buf))
    {
        to_send = (uint16_t)sizeof(s_ep0Buf);
    }

    if (to_send > 0u && data != s_ep0Buf)
    {
        memcpy(s_ep0Buf, data, to_send);
    }

    s_ep0Offset   = 0u;
    s_ep0Remain   = to_send;
    s_ep0NeedsZlp = (to_send > 0u) && (to_send < req_len) && ((to_send % USB_EP0_MAX_PKT) == 0u);
    s_ep0State    = EP0_DATA_IN;

    ep0_send_next_chunk(hpcd);
}

static void ep0_send_status_in(PCD_HandleTypeDef *hpcd)
{
    s_ep0State = EP0_STATUS_IN;
    (void)HAL_PCD_EP_Transmit(hpcd, 0x00u, NULL, 0u);
}

static void ep0_stall(PCD_HandleTypeDef *hpcd)
{
    s_ep0State = EP0_IDLE;
    (void)HAL_PCD_EP_SetStall(hpcd, 0x80u);
    (void)HAL_PCD_EP_SetStall(hpcd, 0x00u);
}

static void release_tx_waiter_from_isr(void)
{
    bool was_busy = s_txBusy;
    s_txBusy      = false;
    s_txNeedsZlp  = false;
    if (was_busy && s_txDone != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        BaseType_t woken = pdFALSE;
        (void)xSemaphoreGiveFromISR(s_txDone, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static void post_usb_event_from_isr(uint32_t event_bits)
{
    s_usbEvents |= event_bits;
    if (s_rxTask != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR(s_rxTask, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

/* ==== HAL PCD Callbacks (executed in OTG_FS_IRQHandler context) ========== */

void HAL_PCD_ResetCallback(PCD_HandleTypeDef *hpcd)
{
    if (hpcd->Instance != USB_OTG_FS)
    {
        return;
    }

    bool was_active = s_usbConfigured || s_usbDtr;
    s_usbConfigured = false;
    s_usbDtr        = false;
    s_ep0State      = EP0_IDLE;
    (void)HAL_PCD_EP_Flush(hpcd, USB_EP_CDC_IN);
    release_tx_waiter_from_isr();
    if (was_active)
    {
        post_usb_event_from_isr(VSO_USB_EVENT_DISCONNECTED);
    }

    (void)HAL_PCD_EP_Open(hpcd, 0x00u, USB_EP0_MAX_PKT, EP_TYPE_CTRL);
    (void)HAL_PCD_EP_Open(hpcd, 0x80u, USB_EP0_MAX_PKT, EP_TYPE_CTRL);
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *hpcd)
{
    if (hpcd->Instance != USB_OTG_FS)
    {
        return;
    }

    s_usbConfigured = false;
    s_usbDtr        = false;
    (void)HAL_PCD_EP_Flush(hpcd, USB_EP_CDC_IN);
    release_tx_waiter_from_isr();
    post_usb_event_from_isr(VSO_USB_EVENT_DISCONNECTED);
}

void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *hpcd)
{
    if (hpcd->Instance != USB_OTG_FS)
    {
        return;
    }

    bool was_active = s_usbConfigured || s_usbDtr;
    s_usbConfigured = false;
    s_usbDtr        = false;
    (void)HAL_PCD_EP_Flush(hpcd, USB_EP_CDC_IN);
    release_tx_waiter_from_isr();
    if (was_active)
    {
        post_usb_event_from_isr(VSO_USB_EVENT_DISCONNECTED);
    }
}

void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *hpcd)
{
    if (hpcd->Instance != USB_OTG_FS)
    {
        return;
    }

    const uint8_t *setup = (const uint8_t *)hpcd->Setup;
    uint8_t  bmReqType   = setup[0];
    uint8_t  bRequest    = setup[1];
    uint16_t wValue      = (uint16_t)setup[2] | ((uint16_t)setup[3] << 8);
    uint16_t wIndex      = (uint16_t)setup[4] | ((uint16_t)setup[5] << 8);
    uint16_t wLength     = (uint16_t)setup[6] | ((uint16_t)setup[7] << 8);

    uint8_t reqType = bmReqType & 0x60u;

    /* ---- Standard USB 2.0 Requests ---- */
    if (reqType == 0x00u)
    {
        switch (bRequest)
        {
            case USB_REQ_SET_ADDRESS:
                (void)HAL_PCD_SetAddress(hpcd, (uint8_t)(wValue & 0x7Fu));
                ep0_send_status_in(hpcd);
                return;

            case USB_REQ_GET_DESCRIPTOR:
            {
                uint8_t descType = (uint8_t)(wValue >> 8);
                uint8_t descIdx  = (uint8_t)(wValue & 0xFFu);

                if (descType == USB_DESC_TYPE_DEVICE)
                {
                    ep0_start_data_in(hpcd, kDeviceDesc, (uint16_t)sizeof(kDeviceDesc), wLength);
                    return;
                }
                if (descType == USB_DESC_TYPE_CONFIG)
                {
                    ep0_start_data_in(hpcd, kConfigDesc, (uint16_t)sizeof(kConfigDesc), wLength);
                    return;
                }
                if (descType == USB_DESC_TYPE_STRING)
                {
                    if (descIdx == 0u)
                    {
                        ep0_start_data_in(hpcd, kLangIdDesc, (uint16_t)sizeof(kLangIdDesc), wLength);
                        return;
                    }
                    if (descIdx == 1u)
                    {
                        uint16_t n = build_ascii_string_desc("VMX Serial Observer", s_ep0Buf, sizeof(s_ep0Buf));
                        ep0_start_data_in(hpcd, s_ep0Buf, n, wLength);
                        return;
                    }
                    if (descIdx == 2u)
                    {
                        uint16_t n = build_ascii_string_desc("VSO Audio Controller", s_ep0Buf, sizeof(s_ep0Buf));
                        ep0_start_data_in(hpcd, s_ep0Buf, n, wLength);
                        return;
                    }
                    if (descIdx == 3u)
                    {
                        char uid[24];
                        format_uid_serial(uid, sizeof(uid));
                        uint16_t n = build_ascii_string_desc(uid, s_ep0Buf, sizeof(s_ep0Buf));
                        ep0_start_data_in(hpcd, s_ep0Buf, n, wLength);
                        return;
                    }
                }
                ep0_stall(hpcd);
                return;
            }

            case USB_REQ_SET_CONFIGURATION:
                if ((wValue & 0xFFu) == 1u)
                {
                    (void)HAL_PCD_EP_Open(hpcd, USB_EP_CDC_IN,  USB_CDC_DATA_MAX_PKT, EP_TYPE_BULK);
                    (void)HAL_PCD_EP_Open(hpcd, USB_EP_CDC_OUT, USB_CDC_DATA_MAX_PKT, EP_TYPE_BULK);
                    (void)HAL_PCD_EP_Open(hpcd, USB_EP_CDC_CMD, USB_CDC_CMD_MAX_PKT,  EP_TYPE_INTR);
                    (void)HAL_PCD_EP_Receive(hpcd, USB_EP_CDC_OUT, s_ep1OutBuf, USB_CDC_DATA_MAX_PKT);
                    s_usbConfigured = true;
                    s_txBusy        = false;
                    s_txNeedsZlp    = false;
                    ep0_send_status_in(hpcd);
                    post_usb_event_from_isr(VSO_USB_EVENT_CONFIGURED);
                }
                else if ((wValue & 0xFFu) == 0u)
                {
                    s_usbConfigured = false;
                    s_usbDtr        = false;
                    (void)HAL_PCD_EP_Flush(hpcd, USB_EP_CDC_IN);
                    release_tx_waiter_from_isr();
                    (void)HAL_PCD_EP_Close(hpcd, USB_EP_CDC_IN);
                    (void)HAL_PCD_EP_Close(hpcd, USB_EP_CDC_OUT);
                    (void)HAL_PCD_EP_Close(hpcd, USB_EP_CDC_CMD);
                    ep0_send_status_in(hpcd);
                    post_usb_event_from_isr(VSO_USB_EVENT_DISCONNECTED);
                }
                else
                {
                    ep0_stall(hpcd);
                }
                return;

            case USB_REQ_GET_CONFIGURATION:
            {
                uint8_t cfg = s_usbConfigured ? 1u : 0u;
                ep0_start_data_in(hpcd, &cfg, 1u, wLength);
                return;
            }

            case USB_REQ_GET_STATUS:
            {
                uint8_t st[2] = { 0u, 0u };
                ep0_start_data_in(hpcd, st, 2u, wLength);
                return;
            }

            case USB_REQ_CLEAR_FEATURE:
                if ((bmReqType & 0x1Fu) == 0x02u && wValue == 0u)
                {
                    (void)HAL_PCD_EP_ClrStall(hpcd, (uint8_t)wIndex);
                }
                ep0_send_status_in(hpcd);
                return;

            case USB_REQ_SET_FEATURE:
                ep0_send_status_in(hpcd);
                return;

            case USB_REQ_GET_INTERFACE:
            {
                uint8_t alt = 0u;
                ep0_start_data_in(hpcd, &alt, 1u, wLength);
                return;
            }

            case USB_REQ_SET_INTERFACE:
                ep0_send_status_in(hpcd);
                return;

            default:
                ep0_stall(hpcd);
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
                    s_ep0State = EP0_DATA_OUT_LINE_CODING;
                    (void)HAL_PCD_EP_Receive(hpcd, 0x00u, s_lineCodingRx, 7u);
                }
                else
                {
                    ep0_send_status_in(hpcd);
                }
                return;

            case CDC_REQ_GET_LINE_CODING:
                ep0_start_data_in(hpcd, s_lineCoding, 7u, wLength);
                return;

            case CDC_REQ_SET_CONTROL_LINE_STATE:
            {
                bool prev_dtr = s_usbDtr;
                bool new_dtr  = ((wValue & 0x01u) != 0u);
                s_usbDtr      = new_dtr;
                ep0_send_status_in(hpcd);
                if (new_dtr && !prev_dtr)
                {
                    post_usb_event_from_isr(VSO_USB_EVENT_DTR_ASSERTED);
                }
                else if (!new_dtr && prev_dtr)
                {
                    /* Host closed the Virtual COM Port (graceful close or SIGKILL/crash):
                     * flush any queued Bulk IN packet and wake ProtocolTask immediately. */
                    (void)HAL_PCD_EP_Flush(hpcd, USB_EP_CDC_IN);
                    release_tx_waiter_from_isr();
                    post_usb_event_from_isr(VSO_USB_EVENT_DTR_DROPPED);
                }
                return;
            }

            case CDC_REQ_SEND_BREAK:
                ep0_send_status_in(hpcd);
                return;

            default:
                ep0_stall(hpcd);
                return;
        }
    }

    ep0_stall(hpcd);
}

void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    if (hpcd->Instance != USB_OTG_FS)
    {
        return;
    }

    if (epnum == 0u)
    {
        if (s_ep0State == EP0_DATA_IN)
        {
            if (s_ep0Remain > 0u)
            {
                ep0_send_next_chunk(hpcd);
            }
            else if (s_ep0NeedsZlp)
            {
                s_ep0NeedsZlp = false;
                (void)HAL_PCD_EP_Transmit(hpcd, 0x00u, NULL, 0u);
            }
            else
            {
                s_ep0State = EP0_STATUS_OUT;
                (void)HAL_PCD_EP_Receive(hpcd, 0x00u, NULL, 0u);
            }
        }
        else if (s_ep0State == EP0_STATUS_IN)
        {
            s_ep0State = EP0_IDLE;
        }
        return;
    }

    if (epnum == (USB_EP_CDC_IN & 0x0Fu))
    {
        if (s_txNeedsZlp)
        {
            s_txNeedsZlp = false;
            (void)HAL_PCD_EP_Transmit(hpcd, USB_EP_CDC_IN, NULL, 0u);
            return;
        }
        release_tx_waiter_from_isr();
    }
}

void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    if (hpcd->Instance != USB_OTG_FS)
    {
        return;
    }

    if (epnum == 0u)
    {
        if (s_ep0State == EP0_DATA_OUT_LINE_CODING)
        {
            memcpy(s_lineCoding, s_lineCodingRx, 7u);
            ep0_send_status_in(hpcd);
        }
        else
        {
            s_ep0State = EP0_IDLE;
        }
        return;
    }

    if (epnum == (USB_EP_CDC_OUT & 0x0Fu))
    {
        uint32_t rxCount  = HAL_PCD_EP_GetRxCount(hpcd, USB_EP_CDC_OUT);
        bool     sawDelim = false;

        for (uint32_t i = 0u; i < rxCount; ++i)
        {
            uint8_t  b    = s_ep1OutBuf[i];
            uint32_t head = s_rxHead;
            if ((head - s_rxTail) < USB_RX_RING_SIZE)
            {
                s_rxRing[head & USB_RX_RING_MASK] = b;
                s_rxHead = head + 1u;
            }
            if (b == VSO_FRAME_DELIMITER)
            {
                sawDelim = true;
            }
        }

        /* Re-arm Bulk OUT immediately to keep USB throughput high. */
        (void)HAL_PCD_EP_Receive(hpcd, USB_EP_CDC_OUT, s_ep1OutBuf, USB_CDC_DATA_MAX_PKT);

        if (s_rxTask != NULL && (sawDelim || rxCount > 0u))
        {
            BaseType_t woken = pdFALSE;
            vTaskNotifyGiveFromISR(s_rxTask, &woken);
            portYIELD_FROM_ISR(woken);
        }
    }
}

/* ==== Public API ========================================================= */

bool vso_serial_usb_init(TaskHandle_t rx_notify_task)
{
    s_rxHead        = 0u;
    s_rxTail        = 0u;
    s_usbConfigured = false;
    s_usbDtr        = false;
    s_usbEvents     = 0u;
    s_txBusy        = false;
    s_txNeedsZlp    = false;
    s_rxTask        = rx_notify_task;

    /* Probe OTG_FS hardware presence first (real STM32F4 OTG_FS CID is 0x00001xxx;
     * emulators like Renode return 0x00000000 or dummy tag 0x80000000). */
    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();
    uint32_t cid = USB_OTG_FS->CID;
    if (cid == 0u || (cid & 0xFFFF0000u) != 0u)
    {
        __HAL_RCC_USB_OTG_FS_CLK_DISABLE();
        s_usbPresent = false;
        return false;
    }
    s_usbPresent = true;

    if (s_txDone == NULL)
    {
        s_txDone = xSemaphoreCreateBinary();
    }
    if (s_txMutex == NULL)
    {
        s_txMutex = xSemaphoreCreateMutex();
    }
    if (s_txDone == NULL || s_txMutex == NULL)
    {
        return false;
    }

    g_vsoPcd.Instance                 = USB_OTG_FS;
    g_vsoPcd.Init.dev_endpoints       = 4u;
    g_vsoPcd.Init.speed               = PCD_SPEED_FULL;
    g_vsoPcd.Init.dma_enable          = DISABLE;
    g_vsoPcd.Init.phy_itface          = PCD_PHY_EMBEDDED;
    g_vsoPcd.Init.Sof_enable          = DISABLE;
    g_vsoPcd.Init.low_power_enable    = DISABLE;
    g_vsoPcd.Init.lpm_enable          = DISABLE;
    /* PA9 is used for USART1_TX on the Black Pill (not USB VBUS sensing). */
    g_vsoPcd.Init.vbus_sensing_enable = DISABLE;
    g_vsoPcd.Init.use_dedicated_ep1   = DISABLE;

    if (HAL_PCD_Init(&g_vsoPcd) != HAL_OK)
    {
        return false;
    }

    /* Total OTG_FS FIFO RAM = 320 words (1280 bytes): 128 + 32 + 128 + 16 = 304 words. */
    (void)HAL_PCDEx_SetRxFiFo(&g_vsoPcd, 0x80u);
    (void)HAL_PCDEx_SetTxFiFo(&g_vsoPcd, 0u, 0x20u);
    (void)HAL_PCDEx_SetTxFiFo(&g_vsoPcd, 1u, 0x80u);
    (void)HAL_PCDEx_SetTxFiFo(&g_vsoPcd, 2u, 0x10u);

    return HAL_PCD_Start(&g_vsoPcd) == HAL_OK;
}

void vso_serial_usb_set_rx_task(TaskHandle_t rx_notify_task)
{
    taskENTER_CRITICAL();
    s_rxTask = rx_notify_task;
    taskEXIT_CRITICAL();
}

bool vso_serial_usb_is_present(void)
{
    return s_usbPresent;
}

bool vso_serial_usb_is_ready(void)
{
    return s_usbPresent && s_usbConfigured;
}

bool vso_serial_usb_is_dtr_active(void)
{
    return s_usbPresent && s_usbConfigured && s_usbDtr;
}

uint32_t vso_serial_usb_take_events(void)
{
    taskENTER_CRITICAL();
    uint32_t ev = s_usbEvents;
    s_usbEvents = 0u;
    taskEXIT_CRITICAL();
    return ev;
}

size_t vso_serial_usb_read(uint8_t *dst, size_t max_len)
{
    if (dst == NULL || max_len == 0u)
    {
        return 0u;
    }

    size_t   count = 0u;
    uint32_t tail  = s_rxTail;
    uint32_t head  = s_rxHead;

    while (count < max_len && tail != head)
    {
        dst[count++] = s_rxRing[tail & USB_RX_RING_MASK];
        tail++;
    }

    s_rxTail = tail;
    return count;
}

bool vso_serial_usb_write(const uint8_t *data, size_t len)
{
    if (!vso_serial_usb_is_ready() || data == NULL || len == 0u || len > USB_TX_BUF_SIZE)
    {
        return false;
    }

    if (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING)
    {
        return false;
    }

    if (xSemaphoreTake(s_txMutex, pdMS_TO_TICKS(50u)) != pdTRUE)
    {
        return false;
    }

    if (!vso_serial_usb_is_ready())
    {
        (void)xSemaphoreGive(s_txMutex);
        return false;
    }

    /* If a previous packet is still waiting in EP1 IN (host port not opened yet),
     * wait briefly for it to drain rather than corrupting an active transfer. */
    if (s_txBusy)
    {
        if (xSemaphoreTake(s_txDone, pdMS_TO_TICKS(50u)) != pdTRUE || s_txBusy)
        {
            (void)xSemaphoreGive(s_txMutex);
            return false;
        }
    }

    memcpy(s_txBuf, data, len);
    s_txNeedsZlp = ((len % USB_CDC_DATA_MAX_PKT) == 0u);
    s_txBusy     = true;

    (void)xSemaphoreTake(s_txDone, 0u);
    HAL_StatusTypeDef st = HAL_PCD_EP_Transmit(&g_vsoPcd, USB_EP_CDC_IN, s_txBuf, (uint32_t)len);
    if (st != HAL_OK)
    {
        s_txBusy     = false;
        s_txNeedsZlp = false;
        (void)xSemaphoreGive(s_txMutex);
        return false;
    }

    /* Wait up to 50 ms for the host to pull the packet; if the port isn't open yet,
     * leave the armed packet sitting cleanly in EP1 IN for instant delivery on open. */
    BaseType_t ok = xSemaphoreTake(s_txDone, pdMS_TO_TICKS(50u));

    (void)xSemaphoreGive(s_txMutex);
    return (ok == pdTRUE);
}
