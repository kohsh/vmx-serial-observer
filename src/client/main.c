/**
 * @file client/main.c
 * @ingroup vso_client_firmware
 * @brief STM32F411CE FreeRTOS embedded audio-mixer controller entry point and task wiring.
 *
 * Coordinates three statically prioritized FreeRTOS tasks sharing a mutex-protected
 * @ref vso_client_core model:
 * - `ProtocolTask` (priority +3): drives the production USB-C CDC link (`PA11`/`PA12`) on
 *   real STM32F411CE hardware (with `USART1` dedicated exclusively to debug logs via the
 *   WeAct Mini Debugger), or falls back to `USART1` only on emulators lacking USB OTG FS
 *   silicon (such as Renode). Advances @ref vso_client_proto, reacts immediately to USB DTR
 *   drops and `VSO_MSG_SERVER_GOODBYE`, and updates link status LED (`PC13`).
 * - `InputTask` (priority +2): polls TIM3/TIM4 hardware quadrature encoders and debounced
 *   PB3/PB8 pushbuttons at 100 Hz via @ref vso_client_drivers.
 * - `DisplayTask` (priority +1): snapshots state under mutex, advances peak-hold ballistics,
 *   and renders dirty 24 px RGB565 strips via @ref vso_client_ui over SPI1 + DMA2 ping-pong buffers.
 */

/* ==== Application & Core Includes ======================================== */
#include "board_pinout.h"
#include "drivers/backlight.h"
#include "drivers/encoder.h"
#include "drivers/serial_uart.h"
#include "drivers/serial_usb.h"
#include "drivers/st7789.h"

#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/client_core/client_ui.h>

#include <stm32f4xx_hal.h>
#include <FreeRTOS.h>
#include <queue.h>
#include <semphr.h>
#include <task.h>

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ==== Task Sizing & Timing Constants ===================================== */
#define PROTO_TASK_STACK_WORDS      (640u)
#define INPUT_TASK_STACK_WORDS      (256u)
#define DISPLAY_TASK_STACK_WORDS    (640u)

#define PROTO_TASK_PRIORITY         (tskIDLE_PRIORITY + 3u)
#define INPUT_TASK_PRIORITY         (tskIDLE_PRIORITY + 2u)
#define DISPLAY_TASK_PRIORITY       (tskIDLE_PRIORITY + 1u)

#define INPUT_QUEUE_LENGTH          (16u)
#define INPUT_POLL_PERIOD_MS        (10u)
#define DISPLAY_FRAME_PERIOD_MS     (25u) /* Up to 40 FPS */

/* ==== Static Shared State & Ping-Pong Display Buffers ==================== */
static vso_client_state_t s_audioState;
static vso_client_proto_t s_proto;
static vso_client_app_t   s_app;

/* Static snapshot copy used by DisplayTask so mutex is never held across SPI DMA. */
static vso_client_state_t s_renderState;
static vso_client_diag_t  s_renderDiag;

/* 2 x 320 x 24 x 2 B = 30 KB ping-pong RGB565 DMA strip buffers. */
static uint16_t s_stripBufA[VSO_UI_STRIP_PIXELS];
static uint16_t s_stripBufB[VSO_UI_STRIP_PIXELS];

static SemaphoreHandle_t s_stateMutex   = NULL;
static QueueHandle_t     s_inputQueue   = NULL;
static TaskHandle_t      s_protoTask    = NULL;
static TaskHandle_t      s_inputTask    = NULL;
static TaskHandle_t      s_displayTask  = NULL;

static volatile uint16_t s_dirtyStrips  = VSO_UI_ALL_STRIPS_MASK;

/* ==== Debug Console Logging (Dedicated USART1 on Real Hardware) ========== */

static void debug_uart_puts_polling(const char *msg)
{
    if (!vso_serial_usb_is_present() || msg == NULL)
    {
        return;
    }
    size_t len = strlen(msg);
    if (len > 0u && g_vsoUart.Instance != NULL)
    {
        (void)HAL_UART_Transmit(&g_vsoUart, (const uint8_t *)msg, (uint16_t)len, 100u);
    }
}

static void vso_debug_log(const char *fmt, ...)
{
    if (!vso_serial_usb_is_present())
    {
        /* In Renode emulation (no OTG_FS silicon), USART1 carries binary VSO frames. */
        return;
    }

    char    line[160];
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

    vso_serial_uart_write_str(line);
}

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

int __io_putchar(int ch)
{
    if (vso_serial_usb_is_present())
    {
        uint8_t b = (uint8_t)ch;
        (void)vso_serial_uart_write(&b, 1u);
    }
    return ch;
}

/* ==== Private Helpers ==================================================== */

static void Error_Handler(void)
{
    debug_uart_puts_polling("\r\n[VSO][FATAL] Error_Handler halted\r\n");
    __disable_irq();
    while (1) {}
}

static uint32_t rtos_now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void mark_dirty_strips(uint16_t mask)
{
    if (mask == 0u)
    {
        return;
    }
    taskENTER_CRITICAL();
    s_dirtyStrips |= mask;
    taskEXIT_CRITICAL();
    if (s_displayTask != NULL)
    {
        (void)xTaskNotifyGive(s_displayTask);
    }
}

static uint16_t take_dirty_strips(void)
{
    taskENTER_CRITICAL();
    uint16_t mask = s_dirtyStrips;
    s_dirtyStrips = 0u;
    taskEXIT_CRITICAL();
    return mask;
}

static bool link_tx_adapter(const uint8_t *frame, size_t len, void *user_data)
{
    (void)user_data;
    if (vso_serial_usb_is_present())
    {
        /* Real STM32F411CE hardware: production VSO protocol runs exclusively over USB-C CDC. */
        return vso_serial_usb_write(frame, len);
    }
    /* Emulators without USB OTG FS silicon (e.g. Renode): use emulated USART1. */
    return vso_serial_uart_write(frame, len);
}

static size_t link_rx_read(uint8_t *dst, size_t max_len)
{
    if (vso_serial_usb_is_present())
    {
        /* Real STM32F411CE hardware: USART1 is debug-only; never consume protocol bytes from it. */
        return vso_serial_usb_read(dst, max_len);
    }
    return vso_serial_uart_read(dst, max_len);
}

static void lcd_flush_adapter(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pixels,
    void           *user_data)
{
    (void)user_data;
    /* Strip buffers are exclusively owned by DisplayTask; in-place __REV16 is safe. */
    vso_st7789_flush_rect(x0, y0, x1, y1, (uint16_t *)(uintptr_t)pixels);
}

/* ==== Board Clock & Base GPIO Initialization ============================= */

static void initSystemClocks(void)
{
    RCC_OscInitTypeDef rccOscInit = { 0 };
    RCC_ClkInitTypeDef rccClkInit = { 0 };

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    /* 25 MHz HSE -> 96 MHz SYSCLK / HCLK / APB2, 48 MHz APB1 & PLLQ. */
    rccOscInit.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    rccOscInit.HSEState       = RCC_HSE_ON;
    rccOscInit.PLL.PLLState   = RCC_PLL_ON;
    rccOscInit.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    rccOscInit.PLL.PLLM       = 25u;
    rccOscInit.PLL.PLLN       = 192u;
    rccOscInit.PLL.PLLP       = RCC_PLLP_DIV2;
    rccOscInit.PLL.PLLQ       = 4u;
    if (HAL_RCC_OscConfig(&rccOscInit) != HAL_OK)
    {
        Error_Handler();
    }

    rccClkInit.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    rccClkInit.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    rccClkInit.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    rccClkInit.APB1CLKDivider = RCC_HCLK_DIV2;
    rccClkInit.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&rccClkInit, FLASH_LATENCY_3) != HAL_OK)
    {
        Error_Handler();
    }
}

static void initStatusLed(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();

    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin   = VSO_LED_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(VSO_LED_PORT, &gpio);

    /* PC13 is active-low on the Black Pill (start OFF until synced/blinking). */
    HAL_GPIO_WritePin(VSO_LED_PORT, VSO_LED_PIN, GPIO_PIN_SET);
}

/* ==== FreeRTOS Tasks ===================================================== */

static void vProtocolTask(void *pvParameters)
{
    (void)pvParameters;
    uint8_t                 rxChunk[128];
    uint32_t                lastLedMs      = 0u;
    bool                    ledBlink       = false;
    vso_client_link_state_t prevLinkState  = VSO_LINK_DISCONNECTED;

    /* Initialize USB-C CDC after FreeRTOS scheduler is live so OTG_FS IRQs
     * can safely use FreeRTOS FromISR APIs (returns false cleanly in Renode). */
    bool usb_ok = vso_serial_usb_init(xTaskGetCurrentTaskHandle());
    if (vso_serial_usb_is_present())
    {
        /* Dedicated separation on real hardware: USB-C CDC = production protocol,
         * USART1 (Mini Debugger) = debug console exclusively. */
        vso_serial_uart_set_rx_task(NULL);
        vso_debug_log("STM32F411CE boot (96 MHz, FreeRTOS) | prod=USB-C CDC (%s) | debug=USART1 115200",
                      usb_ok ? "started" : "init-failed");
    }
    else
    {
        vso_serial_uart_set_rx_task(xTaskGetCurrentTaskHandle());
    }

    for (;;)
    {
        /* Wake immediately on USB/UART RX or USB lifecycle ISR notification, or every 25 ms for timers. */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(25u));
        uint32_t now = rtos_now_ms();

        bool peak_only     = false;
        bool full_changed  = false;
        bool link_changed  = false;

        /* Handle hardware USB CDC lifecycle events immediately (sub-10 ms disconnect/reconnect). */
        if (vso_serial_usb_is_present())
        {
            uint32_t usb_ev = vso_serial_usb_take_events();
            if ((usb_ev & VSO_USB_EVENT_CONFIGURED) != 0u)
            {
                vso_debug_log("USB-C CDC configured by host");
            }
            if ((usb_ev & (VSO_USB_EVENT_DTR_DROPPED | VSO_USB_EVENT_DISCONNECTED)) != 0u)
            {
                vso_debug_log("USB-C host closed/disconnected (%s) -> immediate link down",
                              ((usb_ev & VSO_USB_EVENT_DISCONNECTED) != 0u) ? "bus disconnect/suspend" : "DTR dropped");
                if (xSemaphoreTake(s_stateMutex, portMAX_DELAY) == pdTRUE)
                {
                    if (vso_client_proto_notify_link_down(&s_proto, now))
                    {
                        link_changed = true;
                    }
                    (void)xSemaphoreGive(s_stateMutex);
                }
            }
            if ((usb_ev & VSO_USB_EVENT_DTR_ASSERTED) != 0u)
            {
                vso_debug_log("USB-C host opened port (DTR asserted) -> immediate CLIENT_HELLO");
                if (xSemaphoreTake(s_stateMutex, portMAX_DELAY) == pdTRUE)
                {
                    if (vso_client_proto_request_hello_now(&s_proto, now))
                    {
                        link_changed = true;
                    }
                    (void)xSemaphoreGive(s_stateMutex);
                }
            }
        }

        /* Drain all queued protocol bytes (USB-C CDC on real hardware; USART1 only in Renode). */
        size_t n = link_rx_read(rxChunk, sizeof(rxChunk));
        while (n > 0u)
        {
            if (xSemaphoreTake(s_stateMutex, portMAX_DELAY) == pdTRUE)
            {
                uint32_t rev_before = s_audioState.revision;
                vso_client_link_state_t ls_before = s_proto.link_state;
                if (vso_client_proto_feed_bytes(&s_proto, rxChunk, n, now))
                {
                    if (s_audioState.revision != rev_before || s_proto.link_state != ls_before)
                    {
                        full_changed = true;
                    }
                    else
                    {
                        peak_only = true;
                    }
                }
                (void)xSemaphoreGive(s_stateMutex);
            }
            n = link_rx_read(rxChunk, sizeof(rxChunk));
        }

        /* Advance handshake retry, keepalive PING, link timeout, and volume coalescer. */
        vso_client_link_state_t link_state = VSO_LINK_DISCONNECTED;
        vso_app_mode_t          cur_mode   = VSO_APP_MODE_MIXER_LIST;
        uint32_t                epoch      = 0u;
        uint32_t                reconnects = 0u;
        size_t                  dev_count  = 0u;
        size_t                  sess_count = 0u;
        if (xSemaphoreTake(s_stateMutex, portMAX_DELAY) == pdTRUE)
        {
            uint32_t rev_before = s_audioState.revision;
            if (vso_client_proto_tick(&s_proto, now))
            {
                link_changed = true;
            }
            if (s_audioState.revision != rev_before)
            {
                full_changed = true;
            }
            link_state = s_proto.link_state;
            cur_mode   = s_app.mode;
            epoch      = s_proto.diag.session_epoch;
            reconnects = s_proto.diag.reconnects;
            dev_count  = s_audioState.device_count;
            sess_count = s_audioState.session_count;
            (void)xSemaphoreGive(s_stateMutex);
        }

        if (link_state != prevLinkState)
        {
            vso_debug_log("Link: %s -> %s (epoch=%lu devs=%u sess=%u reconnects=%lu)",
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
                HAL_GPIO_WritePin(VSO_LED_PORT, VSO_LED_PIN, GPIO_PIN_SET);
            }
        }

        if (link_changed || full_changed)
        {
            mark_dirty_strips(VSO_UI_ALL_STRIPS_MASK);
        }
        else if (peak_only)
        {
            mark_dirty_strips(vso_ui_peak_dirty_mask(cur_mode));
        }

        /* Status LED (PC13 active-low): solid ON when READY, 2 Hz blink while waiting. */
        if (link_state == VSO_LINK_READY)
        {
            HAL_GPIO_WritePin(VSO_LED_PORT, VSO_LED_PIN, GPIO_PIN_RESET);
        }
        else if ((now - lastLedMs) >= 500u)
        {
            lastLedMs = now;
            ledBlink  = !ledBlink;
            HAL_GPIO_WritePin(VSO_LED_PORT, VSO_LED_PIN, ledBlink ? GPIO_PIN_RESET : GPIO_PIN_SET);
        }
    }
}

static void vInputTask(void *pvParameters)
{
    (void)pvParameters;
    TickType_t lastWake = xTaskGetTickCount();
    vso_input_event_t events[4];

    for (;;)
    {
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(INPUT_POLL_PERIOD_MS));

        size_t n = vso_encoder_poll(INPUT_POLL_PERIOD_MS, events, 4u);
        for (size_t i = 0u; i < n; ++i)
        {
            if (xQueueSend(s_inputQueue, &events[i], 0u) == pdPASS && s_displayTask != NULL)
            {
                (void)xTaskNotifyGive(s_displayTask);
            }
        }
    }
}

static void vDisplayTask(void *pvParameters)
{
    (void)pvParameters;

    /* Initialize ST7789VW and backlight once scheduler & timers are live. */
    (void)vso_backlight_init(s_app.settings.backlight_pct);
    (void)vso_st7789_init();

    const vso_ui_target_t uiTarget = {
        .strip_buf_a = s_stripBufA,
        .strip_buf_b = s_stripBufB,
        .flush_fn    = lcd_flush_adapter,
        .user_data   = NULL
    };

    uint32_t lastTickMs   = rtos_now_ms();
    uint32_t lastDiagMs   = lastTickMs;
    uint32_t lastRenderMs = lastTickMs;

    mark_dirty_strips(VSO_UI_ALL_STRIPS_MASK);

    for (;;)
    {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(DISPLAY_FRAME_PERIOD_MS));

        uint32_t now = rtos_now_ms();
        uint32_t dt  = now - lastTickMs;
        lastTickMs   = now;

        bool urgent_input = false;
        uint16_t dirty = take_dirty_strips();

        /* Drain all pending encoder/button events and apply under state mutex. */
        vso_input_event_t ev;
        while (xQueueReceive(s_inputQueue, &ev, 0u) == pdPASS)
        {
            vso_client_app_actions_t act = { 0 };
            if (xSemaphoreTake(s_stateMutex, portMAX_DELAY) == pdTRUE)
            {
                act = vso_client_app_handle_input(&s_app, &s_proto, &ev, now);
                (void)xSemaphoreGive(s_stateMutex);
            }
            if (act.backlight_changed)
            {
                vso_backlight_set(act.effective_backlight_pct);
            }
            if (act.full_redraw || act.ui_dirty)
            {
                dirty        = VSO_UI_ALL_STRIPS_MASK;
                urgent_input = true;
            }
        }

        /* Rate-limit peak-only redraws to ~20 FPS while keeping user inputs instantaneous. */
        if (!urgent_input && dirty != 0u && dirty != VSO_UI_ALL_STRIPS_MASK && (now - lastRenderMs) < 50u)
        {
            taskENTER_CRITICAL();
            s_dirtyStrips |= dirty;
            taskEXIT_CRITICAL();
            continue;
        }

        /* Advance peak-hold ballistics and refresh Diagnostics page periodically. */
        if (xSemaphoreTake(s_stateMutex, portMAX_DELAY) == pdTRUE)
        {
            vso_client_app_sync_scroll(&s_app, &s_audioState);
            if (vso_client_state_tick_peaks(&s_audioState, dt))
            {
                dirty |= vso_ui_peak_dirty_mask(s_app.mode);
            }
            if (s_app.mode == VSO_APP_MODE_DIAGNOSTICS && (now - lastDiagMs) >= 250u)
            {
                lastDiagMs = now;
                dirty      = VSO_UI_ALL_STRIPS_MASK;
            }

            if (dirty != 0u)
            {
                s_renderState = s_audioState;
                vso_client_proto_get_diag(&s_proto, &s_renderDiag);
            }
            (void)xSemaphoreGive(s_stateMutex);
        }

        if (dirty != 0u)
        {
            /* Populate live FreeRTOS telemetry before rendering. */
            s_renderDiag.rtos_free_heap_bytes   = (uint32_t)xPortGetFreeHeapSize();
            s_renderDiag.rtos_min_heap_bytes    = (uint32_t)xPortGetMinimumEverFreeHeapSize();
            s_renderDiag.rtos_proto_stack_hwm   = (s_protoTask != NULL)
                                                      ? (uint16_t)uxTaskGetStackHighWaterMark(s_protoTask)
                                                      : 0u;
            s_renderDiag.rtos_input_stack_hwm   = (s_inputTask != NULL)
                                                      ? (uint16_t)uxTaskGetStackHighWaterMark(s_inputTask)
                                                      : 0u;
            s_renderDiag.rtos_display_stack_hwm = (uint16_t)uxTaskGetStackHighWaterMark(NULL);

            (void)vso_ui_render(&uiTarget, &s_app, &s_renderState, &s_renderDiag, dirty);
            vso_st7789_wait_idle();
            lastRenderMs = now;
        }
    }
}

/* ==== HAL & FreeRTOS Callbacks =========================================== */

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == VSO_LCD_SPI)
    {
        vso_st7789_on_tx_cplt_isr();
    }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    debug_uart_puts_polling("\r\n[VSO][FATAL] Stack overflow in task: ");
    debug_uart_puts_polling(pcTaskName != NULL ? pcTaskName : "?");
    debug_uart_puts_polling("\r\n");
    Error_Handler();
}

void vApplicationMallocFailedHook(void)
{
    debug_uart_puts_polling("\r\n[VSO][FATAL] FreeRTOS heap allocation failed\r\n");
    Error_Handler();
}

/* ==== Entry Point ======================================================== */

int main(void)
{
    HAL_Init();
    initSystemClocks();
    initStatusLed();

    vso_client_state_init(&s_audioState);
    vso_client_app_init(&s_app);
    vso_client_proto_init(&s_proto, &s_audioState, link_tx_adapter, NULL);

    s_stateMutex = xSemaphoreCreateMutex();
    s_inputQueue = xQueueCreate(INPUT_QUEUE_LENGTH, sizeof(vso_input_event_t));
    if (s_stateMutex == NULL || s_inputQueue == NULL)
    {
        Error_Handler();
    }

    if (!vso_serial_uart_init(NULL) || !vso_encoder_init())
    {
        Error_Handler();
    }

    if (xTaskCreate(vProtocolTask, "proto", PROTO_TASK_STACK_WORDS, NULL,
                    PROTO_TASK_PRIORITY, &s_protoTask) != pdPASS ||
        xTaskCreate(vInputTask, "input", INPUT_TASK_STACK_WORDS, NULL,
                    INPUT_TASK_PRIORITY, &s_inputTask) != pdPASS ||
        xTaskCreate(vDisplayTask, "display", DISPLAY_TASK_STACK_WORDS, NULL,
                    DISPLAY_TASK_PRIORITY, &s_displayTask) != pdPASS)
    {
        Error_Handler();
    }

    vTaskStartScheduler();

    Error_Handler();
    return 0;
}
