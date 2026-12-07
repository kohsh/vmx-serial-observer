/**
 * @file system_context.c
 * @ingroup vso_client_firmware
 * @brief Board-agnostic wiring of `vso_system_t` using `vso_board_get_config()`,
 *        `vso::hal`, and `vso::os` factories.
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

/* ==== Trampolines Connecting HAL ISR Hooks to Portable Drivers =========== */

static void uart_rx_trampoline(void *ctx, uint8_t byte)
{
    vso_serial_uart_on_rx_byte_isr((vso_serial_uart_dev_t *)ctx, byte);
}

static void uart_tx_empty_trampoline(void *ctx)
{
    vso_serial_uart_on_tx_empty_isr((vso_serial_uart_dev_t *)ctx);
}

static void spi_tx_cplt_trampoline(void *ctx)
{
    vso_st7789_on_tx_cplt_isr((vso_st7789_dev_t *)ctx);
}

static void usb_reset_trampoline(void *ctx)
{
    vso_serial_usb_on_reset_isr((vso_serial_usb_dev_t *)ctx);
}

static void usb_disconnect_trampoline(void *ctx)
{
    vso_serial_usb_on_disconnect_isr((vso_serial_usb_dev_t *)ctx);
}

static void usb_suspend_trampoline(void *ctx)
{
    vso_serial_usb_on_suspend_isr((vso_serial_usb_dev_t *)ctx);
}

static void usb_setup_trampoline(void *ctx, const uint8_t setup[8])
{
    vso_serial_usb_on_setup_isr((vso_serial_usb_dev_t *)ctx, setup);
}

static void usb_data_in_trampoline(void *ctx, uint8_t epnum)
{
    vso_serial_usb_on_data_in_isr((vso_serial_usb_dev_t *)ctx, epnum);
}

static void usb_data_out_trampoline(void *ctx, uint8_t epnum)
{
    vso_serial_usb_on_data_out_isr((vso_serial_usb_dev_t *)ctx, epnum);
}

static const vso_hal_usb_pcd_callbacks_t kUsbPcdCallbacks = {
    .on_reset      = usb_reset_trampoline,
    .on_disconnect = usb_disconnect_trampoline,
    .on_suspend    = usb_suspend_trampoline,
    .on_setup      = usb_setup_trampoline,
    .on_data_in    = usb_data_in_trampoline,
    .on_data_out   = usb_data_out_trampoline
};

static bool link_tx_adapter(const uint8_t *frame, size_t len, void *user_data)
{
    vso_system_t *sys = (vso_system_t *)user_data;
    if (sys == NULL)
    {
        return false;
    }
    if (vso_serial_usb_is_present(&sys->devices.serial_usb.dev))
    {
        /* Production VSO protocol runs exclusively over native USB-C CDC on real silicon. */
        return vso_serial_usb_write(&sys->devices.serial_usb.dev, frame, len);
    }
    /* Emulators without USB OTG FS silicon (e.g. Renode): use emulated UART. */
    return vso_serial_uart_write(&sys->devices.serial_uart.dev, frame, len);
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

    /* 2. Status LED. */
    if (!vso_hal_gpio_create(&sys->devices.status_led.gpio, &board->led_gpio))
    {
        return false;
    }
    sys->devices.status_led.active_low = board->led_active_low;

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

    /* 5. UART device (debug console on USB-equipped boards; fallback link in emulators). */
    vso_hal_uart_config_t uart_hw_cfg = board->uart;
    uart_hw_cfg.rx_byte_cb            = uart_rx_trampoline;
    uart_hw_cfg.tx_empty_cb           = uart_tx_empty_trampoline;
    uart_hw_cfg.cb_ctx                = &sys->devices.serial_uart.dev;
    if (!vso_hal_uart_create(&sys->devices.serial_uart.hal, &uart_hw_cfg))
    {
        return false;
    }

    const vso_serial_uart_config_t uart_drv_cfg = {
        .uart           = sys->devices.serial_uart.hal.iface,
        .os             = sys->os.api,
        .tx_done_sem    = NULL, /* Created and owned by serial_uart driver. */
        .tx_mutex       = NULL, /* Created and owned by serial_uart driver. */
        .rx_notify_task = NULL,
        .rx_wake_byte   = VSO_FRAME_DELIMITER
    };
    if (!vso_serial_uart_init(&sys->devices.serial_uart.dev, &uart_drv_cfg))
    {
        return false;
    }

    /* 6. Navigation rotary encoder + pushbutton (mode cycle & long-press sleep). */
    if (!vso_hal_quad_timer_create(&sys->devices.enc_nav.timer, &board->enc_nav_timer) ||
        !vso_hal_gpio_create(&sys->devices.enc_nav.button, &board->enc_nav_button))
    {
        return false;
    }

    const vso_encoder_config_t enc_nav_drv_cfg = {
        .timer             = sys->devices.enc_nav.timer.iface,
        .button            = sys->devices.enc_nav.button.iface,
        .counts_per_detent = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounce_ms       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .long_press_ms     = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .button_active_low = board->enc_nav_active_low,
        .enable_long_press = true
    };
    if (!vso_encoder_init(&sys->devices.enc_nav.dev, &enc_nav_drv_cfg))
    {
        return false;
    }

    /* 7. Volume rotary encoder + pushbutton (volume & mute toggle). */
    if (!vso_hal_quad_timer_create(&sys->devices.enc_vol.timer, &board->enc_vol_timer) ||
        !vso_hal_gpio_create(&sys->devices.enc_vol.button, &board->enc_vol_button))
    {
        return false;
    }

    const vso_encoder_config_t enc_vol_drv_cfg = {
        .timer             = sys->devices.enc_vol.timer.iface,
        .button            = sys->devices.enc_vol.button.iface,
        .counts_per_detent = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounce_ms       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .long_press_ms     = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .button_active_low = board->enc_vol_active_low,
        .enable_long_press = false
    };
    if (!vso_encoder_init(&sys->devices.enc_vol.dev, &enc_vol_drv_cfg))
    {
        return false;
    }

    /* 8. Bind USB PCD HAL configuration (started in task_protocol once scheduler is live). */
    vso_hal_usb_pcd_config_t usb_hw_cfg = board->usb_pcd;
    usb_hw_cfg.callbacks                = &kUsbPcdCallbacks;
    usb_hw_cfg.cb_ctx                   = &sys->devices.serial_usb.dev;
    return vso_hal_usb_pcd_create(&sys->devices.serial_usb.pcd, &usb_hw_cfg);
}

bool vso_system_start_usb(vso_system_t *sys, vso_os_task_t *rx_task)
{
    if (sys == NULL || sys->board == NULL || sys->devices.serial_usb.pcd.iface.ops == NULL)
    {
        return false;
    }

    const vso_serial_usb_config_t usb_drv_cfg = {
        .pcd            = sys->devices.serial_usb.pcd.iface,
        .os             = sys->os.api,
        .tx_done_sem    = NULL, /* Created and owned by serial_usb driver when USB silicon exists. */
        .tx_mutex       = NULL, /* Created and owned by serial_usb driver when USB silicon exists. */
        .rx_notify_task = rx_task,
        .vid            = sys->board->usb_vid,
        .pid            = sys->board->usb_pid,
        .manufacturer   = sys->board->usb_manufacturer,
        .product        = sys->board->usb_product,
        .serial_prefix  = sys->board->usb_serial_prefix
    };
    return vso_serial_usb_init(&sys->devices.serial_usb.dev, &usb_drv_cfg);
}

bool vso_system_init_display(vso_system_t *sys)
{
    if (sys == NULL || sys->board == NULL)
    {
        return false;
    }

    const vso_board_config_t *board = sys->board;

    /* 1. Backlight PWM device. */
    if (!vso_hal_pwm_create(&sys->devices.backlight.pwm, &board->backlight_pwm))
    {
        return false;
    }

    const vso_backlight_config_t bl_drv_cfg = {
        .pwm         = sys->devices.backlight.pwm.iface,
        .max_compare = board->backlight_max_cmp,
        .initial_pct = sys->core.app.settings.backlight_pct,
        .active_low  = board->backlight_active_low
    };
    if (!vso_backlight_init(&sys->devices.backlight.dev, &bl_drv_cfg))
    {
        return false;
    }

    /* 2. Display control GPIOs: CS, DC, RST. */
    if (!vso_hal_gpio_create(&sys->devices.display.cs, &board->lcd_cs) ||
        !vso_hal_gpio_create(&sys->devices.display.dc, &board->lcd_dc) ||
        !vso_hal_gpio_create(&sys->devices.display.rst, &board->lcd_rst))
    {
        return false;
    }

    /* 3. Display SPI + TX DMA. */
    vso_hal_spi_config_t spi_hw_cfg = board->lcd_spi;
    spi_hw_cfg.tx_cplt_cb           = spi_tx_cplt_trampoline;
    spi_hw_cfg.tx_cplt_ctx          = &sys->devices.display.dev;
    if (!vso_hal_spi_create(&sys->devices.display.spi, &spi_hw_cfg))
    {
        return false;
    }

    /* 4. ST7789VW portable display driver. */
    const vso_st7789_config_t lcd_drv_cfg = {
        .spi          = sys->devices.display.spi.iface,
        .cs           = sys->devices.display.cs.iface,
        .dc           = sys->devices.display.dc.iface,
        .rst          = sys->devices.display.rst.iface,
        .os           = sys->os.api,
        .dma_done_sem = NULL, /* Created and owned by st7789 driver. */
        .madctl       = board->lcd_madctl,
        .colmod       = board->lcd_colmod
    };
    return vso_st7789_init(&sys->devices.display.dev, &lcd_drv_cfg);
}

/* ==== Runtime System Helpers ============================================= */

void vso_system_set_status_led(const vso_system_t *sys, bool on)
{
    if (sys == NULL)
    {
        return;
    }
    bool pin_high = sys->devices.status_led.active_low ? (!on) : on;
    vso_hal_gpio_write(&sys->devices.status_led.gpio.iface, pin_high);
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
    if (sys == NULL || msg == NULL || !vso_serial_usb_is_present(&sys->devices.serial_usb.dev))
    {
        return;
    }
    vso_serial_uart_write_polling_str(&sys->devices.serial_uart.dev, msg);
}

void vso_system_debug_log(vso_system_t *sys, const char *fmt, ...)
{
    if (sys == NULL || fmt == NULL || !vso_serial_usb_is_present(&sys->devices.serial_usb.dev))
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

    vso_serial_uart_write_str(&sys->devices.serial_uart.dev, line);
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
