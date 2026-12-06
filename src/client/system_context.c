/**
 * @file system_context.c
 * @ingroup vso_client_firmware
 * @brief Board-specific wiring of `vso_system_t` using `board_pinout.h` (passed by pointer).
 *
 * This is the single place where Black Pill pinout/peripheral configuration (`board_pinout.h`)
 * is bound into the concrete STM32 HAL objects and portable drivers inside `vso_system_t`.
 */
#include "system_context.h"
#include "board_pinout.h"

#include <stm32f4xx_hal.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ==== Trampolines Connecting STM32 HAL ISR Hooks to Portable Drivers ===== */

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

static const vso_stm32_usb_pcd_callbacks_t kUsbPcdCallbacks = {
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
    const vso_stm32_clock_config_t clk_cfg = {
        .pll_m           = 25u,
        .pll_n           = 192u,
        .pll_p           = RCC_PLLP_DIV2,
        .pll_q           = 4u,
        .ahb_divider     = RCC_SYSCLK_DIV1,
        .apb1_divider    = RCC_HCLK_DIV2,
        .apb2_divider    = RCC_HCLK_DIV1,
        .flash_latency   = FLASH_LATENCY_3,
        .voltage_scaling = PWR_REGULATOR_VOLTAGE_SCALE1
    };
    if (!vso_stm32_clock_init(&clk_cfg))
    {
        return false;
    }

    __HAL_RCC_GPIOH_CLK_ENABLE();
    sys->hal.os = vso_stm32_freertos_os();

    /* 2. Status LED (Black Pill PC13, active-low, starts OFF). */
    const vso_stm32_gpio_config_t led_cfg = {
        .port         = VSO_LED_PORT,
        .pin          = VSO_LED_PIN,
        .mode         = GPIO_MODE_OUTPUT_PP,
        .pull         = GPIO_NOPULL,
        .speed        = GPIO_SPEED_FREQ_LOW,
        .initial_high = true
    };
    if (!vso_stm32_gpio_init(&sys->hal.led_gpio, &led_cfg))
    {
        return false;
    }
    sys->devices.status_led            = vso_stm32_gpio_as_hal(&sys->hal.led_gpio);
    sys->devices.status_led_active_low = true;

    /* 3. Portable client core models (state, app, protocol engine). */
    vso_client_state_init(&sys->core.audio_state);
    vso_client_app_init(&sys->core.app);
    vso_client_proto_init(&sys->core.proto, &sys->core.audio_state, link_tx_adapter, sys);
    sys->core.dirty_strips = VSO_UI_ALL_STRIPS_MASK;

    /* 4. FreeRTOS synchronization primitives (all owned inside sys->rtos). */
    sys->rtos.state_mutex     = xSemaphoreCreateMutex();
    sys->rtos.input_queue     = xQueueCreate(VSO_INPUT_QUEUE_LENGTH, sizeof(vso_input_event_t));
    sys->rtos.display_dma_sem = xSemaphoreCreateBinary();
    sys->rtos.uart_tx_done_sem = xSemaphoreCreateBinary();
    sys->rtos.uart_tx_mutex   = xSemaphoreCreateMutex();
    sys->rtos.usb_tx_done_sem = xSemaphoreCreateBinary();
    sys->rtos.usb_tx_mutex    = xSemaphoreCreateMutex();

    if (sys->rtos.state_mutex == NULL ||
        sys->rtos.input_queue == NULL ||
        sys->rtos.display_dma_sem == NULL ||
        sys->rtos.uart_tx_done_sem == NULL ||
        sys->rtos.uart_tx_mutex == NULL ||
        sys->rtos.usb_tx_done_sem == NULL ||
        sys->rtos.usb_tx_mutex == NULL)
    {
        return false;
    }

    /* 5. USART1 HAL + portable UART driver (debug console on real silicon; VSO link in Renode). */
    const vso_stm32_uart_config_t uart_hw_cfg = {
        .instance    = VSO_UART_INSTANCE,
        .baudrate    = VSO_UART_BAUDRATE,
        .pin_tx      = { VSO_UART_TX_PORT, VSO_UART_TX_PIN, GPIO_PULLUP, GPIO_SPEED_FREQ_VERY_HIGH, VSO_UART_AF },
        .pin_rx      = { VSO_UART_RX_PORT, VSO_UART_RX_PIN, GPIO_PULLUP, GPIO_SPEED_FREQ_VERY_HIGH, VSO_UART_AF },
        .irqn        = USART1_IRQn,
        .irq_prio    = VSO_IRQ_PRIO_UART,
        .rx_byte_cb  = uart_rx_trampoline,
        .tx_empty_cb = uart_tx_empty_trampoline,
        .cb_ctx      = &sys->devices.serial_uart
    };
    if (!vso_stm32_uart_init(&sys->hal.uart, &uart_hw_cfg))
    {
        return false;
    }

    const vso_serial_uart_config_t uart_drv_cfg = {
        .uart           = vso_stm32_uart_as_hal(&sys->hal.uart),
        .os             = sys->hal.os,
        .tx_done_sem    = sys->rtos.uart_tx_done_sem,
        .tx_mutex       = sys->rtos.uart_tx_mutex,
        .rx_notify_task = NULL
    };
    if (!vso_serial_uart_init(&sys->devices.serial_uart, &uart_drv_cfg))
    {
        return false;
    }

    /* 6. Encoder 1 (NAV: TIM4 PB6/PB7 + PB8 pushbutton) -> Mode cycle & long-press sleep. */
    const vso_stm32_quad_timer_config_t enc_nav_tim_cfg = {
        .instance  = VSO_ENC1_TIM,
        .ic_filter = 0x06u,
        .pin_a     = { VSO_ENC1_A_PORT, VSO_ENC1_A_PIN, GPIO_PULLUP, GPIO_SPEED_FREQ_LOW, VSO_ENC1_TIM_AF },
        .pin_b     = { VSO_ENC1_B_PORT, VSO_ENC1_B_PIN, GPIO_PULLUP, GPIO_SPEED_FREQ_LOW, VSO_ENC1_TIM_AF }
    };
    const vso_stm32_gpio_config_t enc_nav_sw_cfg = {
        .port         = VSO_ENC1_SW_PORT,
        .pin          = VSO_ENC1_SW_PIN,
        .mode         = GPIO_MODE_INPUT,
        .pull         = GPIO_PULLUP,
        .speed        = GPIO_SPEED_FREQ_LOW,
        .initial_high = true
    };
    if (!vso_stm32_quad_timer_init(&sys->hal.enc_nav_timer, &enc_nav_tim_cfg) ||
        !vso_stm32_gpio_init(&sys->hal.enc_nav_sw_gpio, &enc_nav_sw_cfg))
    {
        return false;
    }

    const vso_encoder_config_t enc_nav_drv_cfg = {
        .timer             = vso_stm32_quad_timer_as_hal(&sys->hal.enc_nav_timer),
        .button            = vso_stm32_gpio_as_hal(&sys->hal.enc_nav_sw_gpio),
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
    const vso_stm32_quad_timer_config_t enc_vol_tim_cfg = {
        .instance  = VSO_ENC2_TIM,
        .ic_filter = 0x06u,
        .pin_a     = { VSO_ENC2_A_PORT, VSO_ENC2_A_PIN, GPIO_PULLUP, GPIO_SPEED_FREQ_LOW, VSO_ENC2_TIM_AF },
        .pin_b     = { VSO_ENC2_B_PORT, VSO_ENC2_B_PIN, GPIO_PULLUP, GPIO_SPEED_FREQ_LOW, VSO_ENC2_TIM_AF }
    };
    const vso_stm32_gpio_config_t enc_vol_sw_cfg = {
        .port         = VSO_ENC2_SW_PORT,
        .pin          = VSO_ENC2_SW_PIN,
        .mode         = GPIO_MODE_INPUT,
        .pull         = GPIO_PULLUP,
        .speed        = GPIO_SPEED_FREQ_LOW,
        .initial_high = true
    };
    if (!vso_stm32_quad_timer_init(&sys->hal.enc_vol_timer, &enc_vol_tim_cfg) ||
        !vso_stm32_gpio_init(&sys->hal.enc_vol_sw_gpio, &enc_vol_sw_cfg))
    {
        return false;
    }

    const vso_encoder_config_t enc_vol_drv_cfg = {
        .timer             = vso_stm32_quad_timer_as_hal(&sys->hal.enc_vol_timer),
        .button            = vso_stm32_gpio_as_hal(&sys->hal.enc_vol_sw_gpio),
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
    const vso_stm32_usb_pcd_config_t usb_hw_cfg = {
        .instance  = USB_OTG_FS,
        .pin_dm    = { VSO_USB_PORT, VSO_USB_DM_PIN, GPIO_NOPULL, GPIO_SPEED_FREQ_VERY_HIGH, VSO_USB_AF },
        .pin_dp    = { VSO_USB_PORT, VSO_USB_DP_PIN, GPIO_NOPULL, GPIO_SPEED_FREQ_VERY_HIGH, VSO_USB_AF },
        .irqn      = OTG_FS_IRQn,
        .irq_prio  = VSO_IRQ_PRIO_USB,
        .callbacks = &kUsbPcdCallbacks,
        .cb_ctx    = &sys->devices.serial_usb
    };
    return vso_stm32_usb_pcd_init(&sys->hal.usb_pcd, &usb_hw_cfg);
}

bool vso_system_start_usb(vso_system_t *sys, TaskHandle_t rx_task)
{
    if (sys == NULL)
    {
        return false;
    }

    const vso_serial_usb_config_t usb_drv_cfg = {
        .pcd            = vso_stm32_usb_pcd_as_hal(&sys->hal.usb_pcd),
        .os             = sys->hal.os,
        .tx_done_sem    = sys->rtos.usb_tx_done_sem,
        .tx_mutex       = sys->rtos.usb_tx_mutex,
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
    const vso_stm32_pwm_config_t bl_hw_cfg = {
        .instance  = VSO_LCD_BL_TIM,
        .channel   = VSO_LCD_BL_TIM_CHANNEL,
        .prescaler = 47u,
        .period    = 99u,
        .pin       = { VSO_LCD_BL_PORT, VSO_LCD_BL_PIN, GPIO_NOPULL, GPIO_SPEED_FREQ_LOW, VSO_LCD_BL_AF }
    };
    if (!vso_stm32_pwm_init(&sys->hal.backlight_pwm, &bl_hw_cfg))
    {
        return false;
    }

    const vso_backlight_config_t bl_drv_cfg = {
        .pwm         = vso_stm32_pwm_as_hal(&sys->hal.backlight_pwm),
        .max_compare = 100u,
        .initial_pct = sys->core.app.settings.backlight_pct,
        .active_low  = false
    };
    if (!vso_backlight_init(&sys->devices.backlight, &bl_drv_cfg))
    {
        return false;
    }

    /* 2. LCD Control GPIOs: CS (PA2), DC (PA3), RST (PA4). */
    const vso_stm32_gpio_config_t cs_cfg = {
        .port = VSO_LCD_CS_PORT, .pin = VSO_LCD_CS_PIN,
        .mode = GPIO_MODE_OUTPUT_PP, .pull = GPIO_NOPULL, .speed = GPIO_SPEED_FREQ_HIGH,
        .initial_high = true
    };
    const vso_stm32_gpio_config_t dc_cfg = {
        .port = VSO_LCD_DC_PORT, .pin = VSO_LCD_DC_PIN,
        .mode = GPIO_MODE_OUTPUT_PP, .pull = GPIO_NOPULL, .speed = GPIO_SPEED_FREQ_HIGH,
        .initial_high = true
    };
    const vso_stm32_gpio_config_t rst_cfg = {
        .port = VSO_LCD_RST_PORT, .pin = VSO_LCD_RST_PIN,
        .mode = GPIO_MODE_OUTPUT_PP, .pull = GPIO_NOPULL, .speed = GPIO_SPEED_FREQ_HIGH,
        .initial_high = true
    };
    if (!vso_stm32_gpio_init(&sys->hal.lcd_cs_gpio, &cs_cfg) ||
        !vso_stm32_gpio_init(&sys->hal.lcd_dc_gpio, &dc_cfg) ||
        !vso_stm32_gpio_init(&sys->hal.lcd_rst_gpio, &rst_cfg))
    {
        return false;
    }

    /* 3. SPI1 @ 24 MHz (APB2 96 MHz / 4) + DMA2 Stream 3 Channel 3. */
    const vso_stm32_spi_config_t spi_hw_cfg = {
        .instance           = VSO_LCD_SPI,
        .baudrate_prescaler = SPI_BAUDRATEPRESCALER_4,
        .pin_sck            = { VSO_LCD_SCK_PORT,  VSO_LCD_SCK_PIN,  GPIO_NOPULL, GPIO_SPEED_FREQ_VERY_HIGH, VSO_LCD_SPI_AF },
        .pin_mosi           = { VSO_LCD_MOSI_PORT, VSO_LCD_MOSI_PIN, GPIO_NOPULL, GPIO_SPEED_FREQ_VERY_HIGH, VSO_LCD_SPI_AF },
        .dma_tx_stream      = VSO_SPI_TX_DMA_STREAM,
        .dma_tx_channel     = VSO_SPI_TX_DMA_CHANNEL,
        .dma_tx_irqn        = VSO_SPI_TX_DMA_IRQn,
        .dma_tx_irq_prio    = VSO_IRQ_PRIO_SPI_DMA,
        .tx_cplt_cb         = spi_tx_cplt_trampoline,
        .tx_cplt_ctx        = &sys->devices.display
    };
    if (!vso_stm32_spi_init(&sys->hal.lcd_spi, &spi_hw_cfg))
    {
        return false;
    }

    /* 4. ST7789VW portable display driver. */
    const vso_st7789_config_t lcd_drv_cfg = {
        .spi          = vso_stm32_spi_as_hal(&sys->hal.lcd_spi),
        .cs           = vso_stm32_gpio_as_hal(&sys->hal.lcd_cs_gpio),
        .dc           = vso_stm32_gpio_as_hal(&sys->hal.lcd_dc_gpio),
        .rst          = vso_stm32_gpio_as_hal(&sys->hal.lcd_rst_gpio),
        .os           = sys->hal.os,
        .dma_done_sem = sys->rtos.display_dma_sem,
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

uint32_t vso_system_now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

void vso_system_mark_dirty_strips(vso_system_t *sys, uint16_t mask)
{
    if (sys == NULL || mask == 0u)
    {
        return;
    }
    taskENTER_CRITICAL();
    sys->core.dirty_strips |= mask;
    taskEXIT_CRITICAL();
    if (sys->rtos.display_task != NULL)
    {
        (void)xTaskNotifyGive(sys->rtos.display_task);
    }
}

uint16_t vso_system_take_dirty_strips(vso_system_t *sys)
{
    if (sys == NULL)
    {
        return 0u;
    }
    taskENTER_CRITICAL();
    uint16_t mask          = sys->core.dirty_strips;
    sys->core.dirty_strips = 0u;
    taskEXIT_CRITICAL();
    return mask;
}

void vso_system_restore_dirty_strips(vso_system_t *sys, uint16_t mask)
{
    if (sys == NULL || mask == 0u)
    {
        return;
    }
    taskENTER_CRITICAL();
    sys->core.dirty_strips |= mask;
    taskEXIT_CRITICAL();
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
    uint32_t ms = (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
                      ? (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS)
                      : HAL_GetTick();
    int prefix_len = snprintf(line, sizeof(line), "[%lu ms][VSO] ", (unsigned long)ms);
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
    __disable_irq();
    while (1) {}
}
