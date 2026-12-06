/**
 * @file system_context.c
 * @ingroup vso_client_firmware
 * @brief Board-specific wiring of `vso_system_t` using platform-neutral HAL & OS interfaces.
 *
 * Contains zero STM32 headers and zero FreeRTOS headers; binds `board_pinout.h` constants
 * into opaque HAL handles, opaque OS handles, and standalone drivers inside `vso_system_t`.
 */
#include "system_context.h"
#include "board_pinout.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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
    if (vso_serial_usb_is_present(&sys->devices.serial_usb))
    {
        /* Real STM32F411CE hardware: production VSO protocol runs exclusively over USB-C CDC. */
        return vso_serial_usb_write(&sys->devices.serial_usb, frame, len);
    }
    /* Emulators without USB OTG FS silicon (e.g. Renode): use emulated USART1. */
    return vso_serial_uart_write(&sys->devices.serial_uart, frame, len);
}

/* ==== Board Initialization =============================================== */

bool vso_system_init_pre_scheduler(vso_system_t *sys)
{
    if (sys == NULL)
    {
        return false;
    }

    /* 1. 25 MHz HSE -> 96 MHz SYSCLK / HCLK / APB2, 48 MHz APB1 & PLLQ. */
    const vso_hal_clock_config_t clk_cfg = {
        .pll_m             = 25u,
        .pll_n             = 192u,
        .pll_p             = 2u,
        .pll_q             = 4u,
        .ahb_div           = 1u,
        .apb1_div          = 2u,
        .apb2_div          = 1u,
        .flash_wait_states = 3u,
        .voltage_scale     = 1u
    };
    if (!vso_hal_system_clock_init(&clk_cfg))
    {
        return false;
    }

    sys->hal.os = vso_os_freertos_interface();

    /* 2. Status LED (Black Pill PC13, active-low, starts OFF). */
    const vso_hal_gpio_config_t led_cfg = {
        .port         = VSO_LED_PORT,
        .pin          = VSO_LED_PIN,
        .mode         = VSO_GPIO_MODE_OUTPUT_PP,
        .pull         = VSO_GPIO_PULL_NONE,
        .speed        = VSO_GPIO_SPEED_LOW,
        .initial_high = true
    };
    sys->hal.led_gpio = vso_hal_gpio_init(&sys->hal.led_gpio_storage, &led_cfg);
    if (sys->hal.led_gpio == NULL)
    {
        return false;
    }
    sys->devices.status_led            = vso_hal_gpio_as_interface(sys->hal.led_gpio);
    sys->devices.status_led_active_low = true;

    /* 3. Portable client core models (state, app, protocol engine). */
    vso_client_state_init(&sys->core.audio_state);
    vso_client_app_init(&sys->core.app);
    vso_client_proto_init(&sys->core.proto, &sys->core.audio_state, link_tx_adapter, sys);
    sys->core.dirty_strips = VSO_UI_ALL_STRIPS_MASK;

    /* 4. Opaque OS synchronization primitives (all owned inside sys->os_handles). */
    sys->os_handles.state_mutex      = vso_hal_os_mutex_create(&sys->hal.os);
    sys->os_handles.input_queue      = vso_hal_os_queue_create(
        &sys->hal.os, VSO_INPUT_QUEUE_LENGTH, sizeof(vso_input_event_t));
    sys->os_handles.display_dma_sem  = vso_hal_os_sem_create_binary(&sys->hal.os);
    sys->os_handles.uart_tx_done_sem = vso_hal_os_sem_create_binary(&sys->hal.os);
    sys->os_handles.uart_tx_mutex    = vso_hal_os_mutex_create(&sys->hal.os);
    sys->os_handles.usb_tx_done_sem  = vso_hal_os_sem_create_binary(&sys->hal.os);
    sys->os_handles.usb_tx_mutex     = vso_hal_os_mutex_create(&sys->hal.os);

    if (sys->os_handles.state_mutex == NULL ||
        sys->os_handles.input_queue == NULL ||
        sys->os_handles.display_dma_sem == NULL ||
        sys->os_handles.uart_tx_done_sem == NULL ||
        sys->os_handles.uart_tx_mutex == NULL ||
        sys->os_handles.usb_tx_done_sem == NULL ||
        sys->os_handles.usb_tx_mutex == NULL)
    {
        return false;
    }

    /* 5. USART1 HAL + portable UART driver (debug console on real silicon; VSO link in Renode). */
    const vso_hal_uart_config_t uart_hw_cfg = {
        .uart        = VSO_UART_INSTANCE,
        .baudrate    = VSO_UART_BAUDRATE,
        .pin_tx      = { VSO_UART_TX_PORT, VSO_UART_TX_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_VERY_HIGH, VSO_UART_AF },
        .pin_rx      = { VSO_UART_RX_PORT, VSO_UART_RX_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_VERY_HIGH, VSO_UART_AF },
        .irq_prio    = VSO_IRQ_PRIO_UART,
        .rx_byte_cb  = uart_rx_trampoline,
        .tx_empty_cb = uart_tx_empty_trampoline,
        .cb_ctx      = &sys->devices.serial_uart
    };
    sys->hal.uart = vso_hal_uart_init(&sys->hal.uart_storage, &uart_hw_cfg);
    if (sys->hal.uart == NULL)
    {
        return false;
    }

    const vso_serial_uart_config_t uart_drv_cfg = {
        .uart           = vso_hal_uart_as_interface(sys->hal.uart),
        .os             = sys->hal.os,
        .tx_done_sem    = sys->os_handles.uart_tx_done_sem,
        .tx_mutex       = sys->os_handles.uart_tx_mutex,
        .rx_notify_task = NULL
    };
    if (!vso_serial_uart_init(&sys->devices.serial_uart, &uart_drv_cfg))
    {
        return false;
    }

    /* 6. Encoder 1 (NAV: TIM4 PB6/PB7 + PB8 pushbutton) -> Mode cycle & long-press sleep. */
    const vso_hal_quad_timer_config_t enc_nav_tim_cfg = {
        .timer     = VSO_ENC1_TIMER,
        .ic_filter = 6u,
        .pin_a     = { VSO_ENC1_A_PORT, VSO_ENC1_A_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC1_TIMER_AF },
        .pin_b     = { VSO_ENC1_B_PORT, VSO_ENC1_B_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC1_TIMER_AF }
    };
    const vso_hal_gpio_config_t enc_nav_sw_cfg = {
        .port         = VSO_ENC1_SW_PORT,
        .pin          = VSO_ENC1_SW_PIN,
        .mode         = VSO_GPIO_MODE_INPUT,
        .pull         = VSO_GPIO_PULL_UP,
        .speed        = VSO_GPIO_SPEED_LOW,
        .initial_high = true
    };
    sys->hal.enc_nav_timer   = vso_hal_quad_timer_init(&sys->hal.enc_nav_timer_storage, &enc_nav_tim_cfg);
    sys->hal.enc_nav_sw_gpio = vso_hal_gpio_init(&sys->hal.enc_nav_sw_gpio_storage, &enc_nav_sw_cfg);
    if (sys->hal.enc_nav_timer == NULL || sys->hal.enc_nav_sw_gpio == NULL)
    {
        return false;
    }

    const vso_encoder_config_t enc_nav_drv_cfg = {
        .timer             = vso_hal_quad_timer_as_interface(sys->hal.enc_nav_timer),
        .button            = vso_hal_gpio_as_interface(sys->hal.enc_nav_sw_gpio),
        .counts_per_detent = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounce_ms       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .long_press_ms     = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .button_active_low = true,
        .rotate_kind       = VSO_INPUT_NAV_DELTA,
        .short_press_kind  = VSO_INPUT_MODE_PRESS,
        .long_press_kind   = VSO_INPUT_MODE_LONG_PRESS
    };
    if (!vso_encoder_init(&sys->devices.enc_nav, &enc_nav_drv_cfg))
    {
        return false;
    }

    /* 7. Encoder 2 (VOL: TIM3 PB4/PB5 + PB3 pushbutton) -> Volume & mute toggle. */
    const vso_hal_quad_timer_config_t enc_vol_tim_cfg = {
        .timer     = VSO_ENC2_TIMER,
        .ic_filter = 6u,
        .pin_a     = { VSO_ENC2_A_PORT, VSO_ENC2_A_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC2_TIMER_AF },
        .pin_b     = { VSO_ENC2_B_PORT, VSO_ENC2_B_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC2_TIMER_AF }
    };
    const vso_hal_gpio_config_t enc_vol_sw_cfg = {
        .port         = VSO_ENC2_SW_PORT,
        .pin          = VSO_ENC2_SW_PIN,
        .mode         = VSO_GPIO_MODE_INPUT,
        .pull         = VSO_GPIO_PULL_UP,
        .speed        = VSO_GPIO_SPEED_LOW,
        .initial_high = true
    };
    sys->hal.enc_vol_timer   = vso_hal_quad_timer_init(&sys->hal.enc_vol_timer_storage, &enc_vol_tim_cfg);
    sys->hal.enc_vol_sw_gpio = vso_hal_gpio_init(&sys->hal.enc_vol_sw_gpio_storage, &enc_vol_sw_cfg);
    if (sys->hal.enc_vol_timer == NULL || sys->hal.enc_vol_sw_gpio == NULL)
    {
        return false;
    }

    const vso_encoder_config_t enc_vol_drv_cfg = {
        .timer             = vso_hal_quad_timer_as_interface(sys->hal.enc_vol_timer),
        .button            = vso_hal_gpio_as_interface(sys->hal.enc_vol_sw_gpio),
        .counts_per_detent = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounce_ms       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .long_press_ms     = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .button_active_low = true,
        .rotate_kind       = VSO_INPUT_VOL_DELTA,
        .short_press_kind  = VSO_INPUT_MUTE_PRESS,
        .long_press_kind   = VSO_INPUT_NONE
    };
    if (!vso_encoder_init(&sys->devices.enc_vol, &enc_vol_drv_cfg))
    {
        return false;
    }

    /* 8. Bind USB OTG FS HAL configuration (started in task_protocol once scheduler is live). */
    const vso_hal_usb_pcd_config_t usb_hw_cfg = {
        .usb       = VSO_USB_INSTANCE,
        .pin_dm    = { VSO_USB_PORT, VSO_USB_DM_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_USB_AF },
        .pin_dp    = { VSO_USB_PORT, VSO_USB_DP_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_USB_AF },
        .irq_prio  = VSO_IRQ_PRIO_USB,
        .callbacks = &kUsbPcdCallbacks,
        .cb_ctx    = &sys->devices.serial_usb
    };
    sys->hal.usb_pcd = vso_hal_usb_pcd_init(&sys->hal.usb_pcd_storage, &usb_hw_cfg);
    return sys->hal.usb_pcd != NULL;
}

bool vso_system_start_usb(vso_system_t *sys, vso_os_task_t *rx_task)
{
    if (sys == NULL || sys->hal.usb_pcd == NULL)
    {
        return false;
    }

    const vso_serial_usb_config_t usb_drv_cfg = {
        .pcd            = vso_hal_usb_pcd_as_interface(sys->hal.usb_pcd),
        .os             = sys->hal.os,
        .tx_done_sem    = sys->os_handles.usb_tx_done_sem,
        .tx_mutex       = sys->os_handles.usb_tx_mutex,
        .rx_notify_task = rx_task,
        .manufacturer   = "VMX Serial Observer",
        .product        = "VSO Audio Controller",
        .serial_prefix  = "VSO"
    };
    return vso_serial_usb_init(&sys->devices.serial_usb, &usb_drv_cfg);
}

bool vso_system_init_display(vso_system_t *sys)
{
    if (sys == NULL)
    {
        return false;
    }

    /* 1. Backlight PWM: TIM2_CH2 (PA1) @ 20 kHz (96 MHz / (47+1) / (99+1)). */
    const vso_hal_pwm_config_t bl_hw_cfg = {
        .timer     = VSO_LCD_BL_TIMER,
        .channel   = VSO_LCD_BL_CHANNEL,
        .prescaler = 47u,
        .period    = 99u,
        .pin       = { VSO_LCD_BL_PORT, VSO_LCD_BL_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_LOW, VSO_LCD_BL_AF }
    };
    sys->hal.backlight_pwm = vso_hal_pwm_init(&sys->hal.backlight_pwm_storage, &bl_hw_cfg);
    if (sys->hal.backlight_pwm == NULL)
    {
        return false;
    }

    const vso_backlight_config_t bl_drv_cfg = {
        .pwm         = vso_hal_pwm_as_interface(sys->hal.backlight_pwm),
        .max_compare = 100u,
        .initial_pct = sys->core.app.settings.backlight_pct,
        .active_low  = false
    };
    if (!vso_backlight_init(&sys->devices.backlight, &bl_drv_cfg))
    {
        return false;
    }

    /* 2. LCD Control GPIOs: CS (PA2), DC (PA3), RST (PA4). */
    const vso_hal_gpio_config_t cs_cfg = {
        .port = VSO_LCD_CS_PORT, .pin = VSO_LCD_CS_PIN,
        .mode = VSO_GPIO_MODE_OUTPUT_PP, .pull = VSO_GPIO_PULL_NONE, .speed = VSO_GPIO_SPEED_HIGH,
        .initial_high = true
    };
    const vso_hal_gpio_config_t dc_cfg = {
        .port = VSO_LCD_DC_PORT, .pin = VSO_LCD_DC_PIN,
        .mode = VSO_GPIO_MODE_OUTPUT_PP, .pull = VSO_GPIO_PULL_NONE, .speed = VSO_GPIO_SPEED_HIGH,
        .initial_high = true
    };
    const vso_hal_gpio_config_t rst_cfg = {
        .port = VSO_LCD_RST_PORT, .pin = VSO_LCD_RST_PIN,
        .mode = VSO_GPIO_MODE_OUTPUT_PP, .pull = VSO_GPIO_PULL_NONE, .speed = VSO_GPIO_SPEED_HIGH,
        .initial_high = true
    };
    sys->hal.lcd_cs_gpio  = vso_hal_gpio_init(&sys->hal.lcd_cs_gpio_storage, &cs_cfg);
    sys->hal.lcd_dc_gpio  = vso_hal_gpio_init(&sys->hal.lcd_dc_gpio_storage, &dc_cfg);
    sys->hal.lcd_rst_gpio = vso_hal_gpio_init(&sys->hal.lcd_rst_gpio_storage, &rst_cfg);
    if (sys->hal.lcd_cs_gpio == NULL || sys->hal.lcd_dc_gpio == NULL || sys->hal.lcd_rst_gpio == NULL)
    {
        return false;
    }

    /* 3. SPI1 @ 24 MHz (APB2 96 MHz / 4) + DMA2 Stream 3 Channel 3. */
    const vso_hal_spi_config_t spi_hw_cfg = {
        .spi       = VSO_LCD_SPI,
        .prescaler = VSO_LCD_SPI_PRESCALER,
        .pin_sck   = { VSO_LCD_SCK_PORT,  VSO_LCD_SCK_PIN,  VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_LCD_SPI_AF },
        .pin_mosi  = { VSO_LCD_MOSI_PORT, VSO_LCD_MOSI_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_LCD_SPI_AF },
        .dma_tx    = {
            .enabled    = true,
            .controller = VSO_SPI_TX_DMA_CONTROLLER,
            .stream     = VSO_SPI_TX_DMA_STREAM,
            .channel    = VSO_SPI_TX_DMA_CHANNEL,
            .irq_prio   = VSO_IRQ_PRIO_SPI_DMA
        },
        .tx_cplt_cb  = spi_tx_cplt_trampoline,
        .tx_cplt_ctx = &sys->devices.display
    };
    sys->hal.lcd_spi = vso_hal_spi_init(&sys->hal.lcd_spi_storage, &spi_hw_cfg);
    if (sys->hal.lcd_spi == NULL)
    {
        return false;
    }

    /* 4. ST7789VW portable display driver. */
    const vso_st7789_config_t lcd_drv_cfg = {
        .spi          = vso_hal_spi_as_interface(sys->hal.lcd_spi),
        .cs           = vso_hal_gpio_as_interface(sys->hal.lcd_cs_gpio),
        .dc           = vso_hal_gpio_as_interface(sys->hal.lcd_dc_gpio),
        .rst          = vso_hal_gpio_as_interface(sys->hal.lcd_rst_gpio),
        .os           = sys->hal.os,
        .dma_done_sem = sys->os_handles.display_dma_sem,
        .madctl       = VSO_ST7789_MADCTL_LANDSCAPE,
        .colmod       = VSO_ST7789_COLMOD_RGB565
    };
    return vso_st7789_init(&sys->devices.display, &lcd_drv_cfg);
}

/* ==== Runtime System Helpers ============================================= */

void vso_system_set_status_led(const vso_system_t *sys, bool on)
{
    if (sys == NULL)
    {
        return;
    }
    bool pin_high = sys->devices.status_led_active_low ? (!on) : on;
    vso_hal_gpio_write(&sys->devices.status_led, pin_high);
}

void vso_system_mark_dirty_strips(vso_system_t *sys, uint16_t mask)
{
    if (sys == NULL || mask == 0u)
    {
        return;
    }
    vso_hal_os_enter_critical(&sys->hal.os);
    sys->core.dirty_strips |= mask;
    vso_hal_os_exit_critical(&sys->hal.os);
    vso_hal_os_task_notify_give(&sys->hal.os, sys->os_handles.display_task);
}

uint16_t vso_system_take_dirty_strips(vso_system_t *sys)
{
    if (sys == NULL)
    {
        return 0u;
    }
    vso_hal_os_enter_critical(&sys->hal.os);
    uint16_t mask          = sys->core.dirty_strips;
    sys->core.dirty_strips = 0u;
    vso_hal_os_exit_critical(&sys->hal.os);
    return mask;
}

void vso_system_restore_dirty_strips(vso_system_t *sys, uint16_t mask)
{
    if (sys == NULL || mask == 0u)
    {
        return;
    }
    vso_hal_os_enter_critical(&sys->hal.os);
    sys->core.dirty_strips |= mask;
    vso_hal_os_exit_critical(&sys->hal.os);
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
        /* In Renode emulation (no OTG_FS silicon), USART1 carries binary VSO frames. */
        return;
    }

    char     line[160];
    uint32_t ms         = vso_hal_os_now_ms(&sys->hal.os);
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
