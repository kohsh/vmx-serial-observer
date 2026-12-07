/**
 * @file task_protocol.c
 * @ingroup vso_client_firmware
 * @brief `ProtocolTask` implementation (zero globals, zero STM32/FreeRTOS headers).
 */
#include "task_protocol.h"
#include "system_context.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static const char *link_state_name(vso_client_link_state_t st)
{
    switch (st)
    {
        case VSO_LINK_DISCONNECTED: return "DISCONNECTED";
        case VSO_LINK_HANDSHAKING:  return "HANDSHAKING";
        case VSO_LINK_SYNCING:      return "SYNCING";
        case VSO_LINK_READY:        return "READY";
        default:                    return "UNKNOWN";
    }
}

static size_t link_rx_read(vso_system_t *sys, uint8_t *dst, size_t max_len)
{
    if (vso_serial_usb_is_present(&sys->devices.serial_usb.dev))
    {
        /* USB-equipped hardware: debug UART is log-only; never consume protocol bytes from it. */
        return vso_serial_usb_read(&sys->devices.serial_usb.dev, dst, max_len);
    }
    return vso_serial_uart_read(&sys->devices.serial_uart.dev, dst, max_len);
}

void vso_task_protocol(void *pvParameters)
{
    vso_system_t           *sys           = (vso_system_t *)pvParameters;
    uint8_t                 rxChunk[128];
    uint32_t                lastLedMs     = 0u;
    bool                    ledBlink      = false;
    vso_client_link_state_t prevLinkState = VSO_LINK_DISCONNECTED;
    vso_os_task_t          *self_task     = vso_os_task_current(&sys->os.api);

    /* Initialize USB-C CDC after OS scheduler is live so USB IRQs can safely notify tasks. */
    bool usb_ok = vso_system_start_usb(sys, self_task);
    if (vso_serial_usb_is_present(&sys->devices.serial_usb.dev))
    {
        /* Dedicated separation on real hardware: USB-C CDC = production protocol,
         * board debug UART = debug console exclusively. */
        vso_serial_uart_set_rx_task(&sys->devices.serial_uart.dev, NULL);
        vso_system_debug_log(
            sys,
            "%s | prod=USB-C CDC (%s) | debug=%s",
            (sys->board != NULL && sys->board->boot_banner != NULL) ? sys->board->boot_banner : "VSO boot",
            usb_ok ? "started" : "init-failed",
            (sys->board != NULL && sys->board->debug_uart_label != NULL) ? sys->board->debug_uart_label : "UART");
    }
    else
    {
        vso_serial_uart_set_rx_task(&sys->devices.serial_uart.dev, self_task);
    }

    for (;;)
    {
        /* Wake immediately on USB/UART RX or USB lifecycle ISR notification, or every 25 ms for timers. */
        (void)vso_os_task_notify_take(&sys->os.api, 25u);
        uint32_t now = vso_os_now_ms(&sys->os.api);

        bool peak_only    = false;
        bool full_changed = false;
        bool link_changed = false;

        /* Handle hardware USB CDC lifecycle events immediately (sub-10 ms disconnect/reconnect). */
        if (vso_serial_usb_is_present(&sys->devices.serial_usb.dev))
        {
            uint32_t usb_ev = vso_serial_usb_take_events(&sys->devices.serial_usb.dev);
            if ((usb_ev & VSO_USB_EVENT_CONFIGURED) != 0u)
            {
                vso_system_debug_log(sys, "USB-C CDC configured by host");
            }
            if ((usb_ev & (VSO_USB_EVENT_DTR_DROPPED | VSO_USB_EVENT_DISCONNECTED)) != 0u)
            {
                vso_system_debug_log(
                    sys,
                    "USB-C host closed/disconnected (%s) -> immediate link down",
                    ((usb_ev & VSO_USB_EVENT_DISCONNECTED) != 0u) ? "bus disconnect/suspend" : "DTR dropped");
                if (vso_os_mutex_lock(&sys->os.api, sys->os.state_mutex, VSO_OS_WAIT_FOREVER))
                {
                    if (vso_client_proto_notify_link_down(&sys->core.proto, now))
                    {
                        link_changed = true;
                    }
                    vso_os_mutex_unlock(&sys->os.api, sys->os.state_mutex);
                }
            }
            if ((usb_ev & VSO_USB_EVENT_DTR_ASSERTED) != 0u)
            {
                vso_system_debug_log(sys, "USB-C host opened port (DTR asserted) -> immediate CLIENT_HELLO");
                if (vso_os_mutex_lock(&sys->os.api, sys->os.state_mutex, VSO_OS_WAIT_FOREVER))
                {
                    if (vso_client_proto_request_hello_now(&sys->core.proto, now))
                    {
                        link_changed = true;
                    }
                    vso_os_mutex_unlock(&sys->os.api, sys->os.state_mutex);
                }
            }
        }

        /* Drain all queued protocol bytes (USB-C CDC on USB-equipped hardware; UART in emulator). */
        size_t n = link_rx_read(sys, rxChunk, sizeof(rxChunk));
        while (n > 0u)
        {
            if (vso_os_mutex_lock(&sys->os.api, sys->os.state_mutex, VSO_OS_WAIT_FOREVER))
            {
                uint32_t                rev_before = sys->core.audio_state.revision;
                vso_client_link_state_t ls_before  = sys->core.proto.link_state;
                if (vso_client_proto_feed_bytes(&sys->core.proto, rxChunk, n, now))
                {
                    if (sys->core.audio_state.revision != rev_before ||
                        sys->core.proto.link_state != ls_before)
                    {
                        full_changed = true;
                    }
                    else
                    {
                        peak_only = true;
                    }
                }
                vso_os_mutex_unlock(&sys->os.api, sys->os.state_mutex);
            }
            n = link_rx_read(sys, rxChunk, sizeof(rxChunk));
        }

        /* Advance handshake retry, keepalive PING, link timeout, and volume coalescer. */
        vso_client_link_state_t link_state = VSO_LINK_DISCONNECTED;
        vso_app_mode_t          cur_mode   = VSO_APP_MODE_MIXER_LIST;
        uint32_t                epoch      = 0u;
        uint32_t                reconnects = 0u;
        size_t                  dev_count  = 0u;
        size_t                  sess_count = 0u;
        if (vso_os_mutex_lock(&sys->os.api, sys->os.state_mutex, VSO_OS_WAIT_FOREVER))
        {
            uint32_t rev_before = sys->core.audio_state.revision;
            if (vso_client_proto_tick(&sys->core.proto, now))
            {
                link_changed = true;
            }
            if (sys->core.audio_state.revision != rev_before)
            {
                full_changed = true;
            }
            link_state = sys->core.proto.link_state;
            cur_mode   = sys->core.app.mode;
            epoch      = sys->core.proto.diag.session_epoch;
            reconnects = sys->core.proto.diag.reconnects;
            dev_count  = sys->core.audio_state.device_count;
            sess_count = sys->core.audio_state.session_count;
            vso_os_mutex_unlock(&sys->os.api, sys->os.state_mutex);
        }

        if (link_state != prevLinkState)
        {
            vso_system_debug_log(
                sys,
                "Link: %s -> %s (epoch=%lu devs=%u sess=%u reconnects=%lu)",
                link_state_name(prevLinkState),
                link_state_name(link_state),
                (unsigned long)epoch,
                (unsigned)dev_count,
                (unsigned)sess_count,
                (unsigned long)reconnects);
            prevLinkState = link_state;
            link_changed  = true;
            if (link_state != VSO_LINK_READY)
            {
                /* Immediately extinguish solid-ON LED when leaving READY so disconnect is visible at once. */
                ledBlink  = false;
                lastLedMs = now;
                vso_system_set_status_led(sys, false);
            }
        }

        if (link_changed || full_changed)
        {
            vso_system_mark_dirty_strips(sys, VSO_UI_ALL_STRIPS_MASK);
        }
        else if (peak_only)
        {
            vso_system_mark_dirty_strips(sys, vso_ui_peak_dirty_mask(cur_mode));
        }

        /* Status LED: solid ON when READY, 2 Hz blink while waiting. */
        if (link_state == VSO_LINK_READY)
        {
            vso_system_set_status_led(sys, true);
        }
        else if ((now - lastLedMs) >= 500u)
        {
            lastLedMs = now;
            ledBlink  = !ledBlink;
            vso_system_set_status_led(sys, ledBlink);
        }
    }
}
