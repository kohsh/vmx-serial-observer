/**
 * @file system_context.c
 * @ingroup vso_client_firmware
 * @brief Board-agnostic wiring of `vso_system_t` using `vso_board_get_config()`,
 *        `vso::client_hal`, and `vso::client_os` factories.
 *
 * Contains zero board-specific pinout headers, zero MCU vendor headers, and zero RTOS
 * kernel headers; reads all pin, clock, USB, and peripheral descriptors from the active
 * `VSO_BOARD` package via `vso_board_get_config()`.
 */
#include "system_context.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

_Static_assert(VSO_UART_TX_BUF_SIZE >= VSO_MAX_ENCODED_FRAME_SIZE,
               "UART driver TX staging buffer must fit a full encoded VSO frame");
_Static_assert(VSO_USB_TX_BUF_SIZE >= VSO_MAX_ENCODED_FRAME_SIZE,
               "USB driver TX staging buffer must fit a full encoded VSO frame");

/* ==== Link Transport Adapter ============================================= */

static bool link_tx_adapter(const uint8_t *frame, size_t len, void *user_data)
{
    vso_system_t *sys = (vso_system_t *)user_data;
    if (sys == NULL)
    {
        return false;
    }
    if (vso_serial_usb_is_present(&sys->devices.serial_usb))
    {
        /* Production VSO protocol runs exclusively over native USB-C CDC on real silicon. */
        return vso_serial_usb_write(&sys->devices.serial_usb, frame, len);
    }
    /* Emulators without USB OTG FS silicon (e.g. Renode): use emulated UART. */
    return vso_serial_uart_write(&sys->devices.serial_uart, frame, len);
}

/* ==== Board Initialization =============================================== */

bool vso_system_init_pre_scheduler(vso_system_t *sys)
{
    if (sys == NULL)
    {
        return false;
    }

    const vso_board_config_t *board = vso_board_get_config();
    if (board == NULL)
    {
        return false;
    }
    sys->board = board;

    /* 1. System clock tree from active board configuration. */
    if (!vso_hal_system_clock_init(&board->clock))
    {
        return false;
    }

    /* Obtain the configured OS backend via the OS factory (e.g. FreeRTOS). */
    sys->os.api = vso_os_create();

    /* 2. Status LED driver (owns its GPIO HAL object internally). */
    const vso_led_config_t led_cfg = {
        .gpio_cfg   = &board->led_gpio,
        .active_low = board->led_active_low,
        .initial_on = false
    };
    if (!vso_led_init(&sys->devices.status_led, &led_cfg))
    {
        return false;
    }

    /* 3. Portable client core models (state, app, protocol engine). */
    vso_client_state_init(&sys->core.audio_state);
    vso_client_app_init(&sys->core.app);
    vso_client_proto_init(&sys->core.proto, &sys->core.audio_state, link_tx_adapter, sys);
    sys->core.dirty_strips = VSO_UI_ALL_STRIPS_MASK;

    /* 4. System-wide OS synchronization primitives (device-private handles are owned by drivers). */
    sys->os.state_mutex = vso_os_mutex_create(&sys->os.api);
    sys->os.input_queue = vso_os_queue_create(&sys->os.api, VSO_INPUT_QUEUE_LENGTH, sizeof(vso_input_event_t));
    if (sys->os.state_mutex == NULL || sys->os.input_queue == NULL)
    {
        return false;
    }

    /* 5. UART driver (owns its UART HAL object and private TX sync primitives internally). */
    const vso_serial_uart_config_t uart_drv_cfg = {
        .uart_cfg       = &board->uart,
        .os             = sys->os.api,
        .tx_done_sem    = NULL,
        .tx_mutex       = NULL,
        .rx_notify_task = NULL,
        .rx_wake_byte   = VSO_FRAME_DELIMITER
    };
    if (!vso_serial_uart_init(&sys->devices.serial_uart, &uart_drv_cfg))
    {
        return false;
    }

    /* 6. Navigation rotary encoder + pushbutton (owns its timer & GPIO HAL objects internally). */
    const vso_encoder_config_t enc_nav_drv_cfg = {
        .timer_cfg         = &board->enc_nav_timer,
        .button_cfg        = &board->enc_nav_button,
        .counts_per_detent = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounce_ms       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .long_press_ms     = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .button_active_low = board->enc_nav_active_low,
        .enable_long_press = true
    };
    if (!vso_encoder_init(&sys->devices.enc_nav, &enc_nav_drv_cfg))
    {
        return false;
    }

    /* 7. Volume rotary encoder + pushbutton (owns its timer & GPIO HAL objects internally). */
    const vso_encoder_config_t enc_vol_drv_cfg = {
        .timer_cfg         = &board->enc_vol_timer,
        .button_cfg        = &board->enc_vol_button,
        .counts_per_detent = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounce_ms       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .long_press_ms     = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .button_active_low = board->enc_vol_active_low,
        .enable_long_press = false
    };
    return vso_encoder_init(&sys->devices.enc_vol, &enc_vol_drv_cfg);
}

bool vso_system_start_usb(vso_system_t *sys, vso_os_task_t *rx_task)
{
    if (sys == NULL || sys->board == NULL)
    {
        return false;
    }

    const vso_serial_usb_config_t usb_drv_cfg = {
        .pcd_cfg        = &sys->board->usb_pcd,
        .os             = sys->os.api,
        .tx_done_sem    = NULL,
        .tx_mutex       = NULL,
        .rx_notify_task = rx_task,
        .vid            = sys->board->usb_vid,
        .pid            = sys->board->usb_pid,
        .manufacturer   = sys->board->usb_manufacturer,
        .product        = sys->board->usb_product,
        .serial_prefix  = sys->board->usb_serial_prefix
    };
    return vso_serial_usb_init(&sys->devices.serial_usb, &usb_drv_cfg);
}

bool vso_system_init_display(vso_system_t *sys)
{
    if (sys == NULL || sys->board == NULL)
    {
        return false;
    }

    const vso_board_config_t *board = sys->board;

    /* 1. Backlight PWM driver (owns its PWM HAL object internally). */
    const vso_backlight_config_t bl_drv_cfg = {
        .pwm_cfg     = &board->backlight_pwm,
        .max_compare = board->backlight_max_cmp,
        .initial_pct = sys->core.app.settings.backlight_pct,
        .active_low  = board->backlight_active_low
    };
    if (!vso_backlight_init(&sys->devices.backlight, &bl_drv_cfg))
    {
        return false;
    }

    /* 2. ST7789VW display driver (owns its SPI+DMA and CS/DC/RST GPIO HAL objects internally). */
    const vso_st7789_config_t lcd_drv_cfg = {
        .spi_cfg      = &board->lcd_spi,
        .cs_cfg       = &board->lcd_cs,
        .dc_cfg       = &board->lcd_dc,
        .rst_cfg      = &board->lcd_rst,
        .os           = sys->os.api,
        .dma_done_sem = NULL,
        .madctl       = board->lcd_madctl,
        .colmod       = board->lcd_colmod
    };
    return vso_st7789_init(&sys->devices.display, &lcd_drv_cfg);
}

/* ==== Runtime System Helpers ============================================= */

void vso_system_set_status_led(vso_system_t *sys, bool on)
{
    if (sys == NULL)
    {
        return;
    }
    vso_led_set(&sys->devices.status_led, on);
}

void vso_system_mark_dirty_strips(vso_system_t *sys, uint16_t mask)
{
    if (sys == NULL || mask == 0u)
    {
        return;
    }
    vso_os_enter_critical(&sys->os.api);
    sys->core.dirty_strips |= mask;
    vso_os_exit_critical(&sys->os.api);
    vso_os_task_notify_give(&sys->os.api, sys->os.display_task);
}

uint16_t vso_system_take_dirty_strips(vso_system_t *sys)
{
    if (sys == NULL)
    {
        return 0u;
    }
    vso_os_enter_critical(&sys->os.api);
    uint16_t mask          = sys->core.dirty_strips;
    sys->core.dirty_strips = 0u;
    vso_os_exit_critical(&sys->os.api);
    return mask;
}

void vso_system_restore_dirty_strips(vso_system_t *sys, uint16_t mask)
{
    if (sys == NULL || mask == 0u)
    {
        return;
    }
    vso_os_enter_critical(&sys->os.api);
    sys->core.dirty_strips |= mask;
    vso_os_exit_critical(&sys->os.api);
}

void vso_system_debug_puts_polling(vso_system_t *sys, const char *msg)
{
    if (sys == NULL || msg == NULL || !vso_serial_usb_is_present(&sys->devices.serial_usb))
    {
        return;
    }
    vso_serial_uart_write_polling_str(&sys->devices.serial_uart, msg);
}

void vso_system_debug_log(vso_system_t *sys, const char *fmt, ...)
{
    if (sys == NULL || fmt == NULL || !vso_serial_usb_is_present(&sys->devices.serial_usb))
    {
        /* In Renode emulation (no OTG_FS silicon), UART carries binary VSO frames. */
        return;
    }

    char     line[160];
    uint32_t ms         = vso_os_now_ms(&sys->os.api);
    int      prefix_len = snprintf(line, sizeof(line), "[%lu ms][VSO] ", (unsigned long)ms);
    if (prefix_len < 0)
    {
        return;
    }
    size_t pos = ((size_t)prefix_len < sizeof(line)) ? (size_t)prefix_len : (sizeof(line) - 1u);

    va_list ap;
    va_start(ap, fmt);
    int body_len = vsnprintf(&line[pos], sizeof(line) - pos, fmt, ap);
    va_end(ap);
    if (body_len > 0)
    {
        pos += ((size_t)body_len < (sizeof(line) - pos)) ? (size_t)body_len : (sizeof(line) - pos - 1u);
    }

    if ((pos + 2u) < sizeof(line))
    {
        line[pos++] = '\r';
        line[pos++] = '\n';
        line[pos]   = '\0';
    }
    else
    {
        line[sizeof(line) - 3u] = '\r';
        line[sizeof(line) - 2u] = '\n';
        line[sizeof(line) - 1u] = '\0';
    }

    vso_serial_uart_write_str(&sys->devices.serial_uart, line);
}

void vso_system_fatal_halt(vso_system_t *sys, const char *reason)
{
    if (reason != NULL)
    {
        vso_system_debug_puts_polling(sys, reason);
    }
    vso_system_debug_puts_polling(sys, "\r\n[VSO][FATAL] System halted\r\n");
    vso_hal_system_halt();
}
