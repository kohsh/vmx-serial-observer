/**
 * @file system_context.h
 * @ingroup vso_client_firmware
 * @brief Single global firmware object tree (`vso_system_t`) owning all HAL objects,
 *        driver devices, RTOS handles, and portable client core state.
 *
 * Drivers and STM32 HAL adapters hold zero global state; every device and supporting
 * object lives inside `vso_system_t` and is passed explicitly by pointer.
 */
#pragma once

#include "hal/hal_clock.h"
#include "hal/hal_freertos_os.h"
#include "hal/hal_gpio.h"
#include "hal/hal_pwm.h"
#include "hal/hal_quad_timer.h"
#include "hal/hal_spi.h"
#include "hal/hal_timebase.h"
#include "hal/hal_uart.h"
#include "hal/hal_usb_pcd.h"

#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/client_core/client_ui.h>
#include <vso/drivers/backlight.h>
#include <vso/drivers/encoder.h>
#include <vso/drivers/serial_uart.h>
#include <vso/drivers/serial_usb.h>
#include <vso/drivers/st7789.h>

#include <FreeRTOS.h>
#include <queue.h>
#include <semphr.h>
#include <task.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Task Sizing & Timing Constants ===================================== */
#define VSO_PROTO_TASK_STACK_WORDS      (640u)
#define VSO_INPUT_TASK_STACK_WORDS      (256u)
#define VSO_DISPLAY_TASK_STACK_WORDS    (640u)

#define VSO_PROTO_TASK_PRIORITY         (tskIDLE_PRIORITY + 3u)
#define VSO_INPUT_TASK_PRIORITY         (tskIDLE_PRIORITY + 2u)
#define VSO_DISPLAY_TASK_PRIORITY       (tskIDLE_PRIORITY + 1u)

#define VSO_INPUT_QUEUE_LENGTH          (16u)
#define VSO_INPUT_POLL_PERIOD_MS        (10u)
#define VSO_DISPLAY_FRAME_PERIOD_MS     (25u) /* Up to 40 FPS */

/** @brief All concrete STM32 HAL peripheral objects owned by the system. */
typedef struct vso_system_hal
{
    vso_stm32_timebase_t   timebase;
    vso_stm32_gpio_t       led_gpio;
    vso_stm32_gpio_t       lcd_cs_gpio;
    vso_stm32_gpio_t       lcd_dc_gpio;
    vso_stm32_gpio_t       lcd_rst_gpio;
    vso_stm32_gpio_t       enc_nav_sw_gpio;
    vso_stm32_gpio_t       enc_vol_sw_gpio;
    vso_stm32_pwm_t        backlight_pwm;
    vso_stm32_quad_timer_t enc_nav_timer;
    vso_stm32_quad_timer_t enc_vol_timer;
    vso_stm32_spi_t        lcd_spi;
    vso_stm32_uart_t       uart;
    vso_stm32_usb_pcd_t    usb_pcd;
    vso_hal_os_t           os;
} vso_system_hal_t;

/** @brief All portable driver device instances connected to the board. */
typedef struct vso_system_devices
{
    vso_hal_gpio_t        status_led;
    bool                  status_led_active_low;
    vso_backlight_dev_t   backlight;
    vso_st7789_dev_t      display;
    vso_encoder_dev_t     enc_nav;
    vso_encoder_dev_t     enc_vol;
    vso_serial_uart_dev_t serial_uart;
    vso_serial_usb_dev_t  serial_usb;
} vso_system_devices_t;

/** @brief All FreeRTOS handles owned by the application. */
typedef struct vso_system_rtos
{
    SemaphoreHandle_t state_mutex;
    QueueHandle_t     input_queue;
    SemaphoreHandle_t display_dma_sem;
    SemaphoreHandle_t uart_tx_done_sem;
    SemaphoreHandle_t uart_tx_mutex;
    SemaphoreHandle_t usb_tx_done_sem;
    SemaphoreHandle_t usb_tx_mutex;
    TaskHandle_t      protocol_task;
    TaskHandle_t      input_task;
    TaskHandle_t      display_task;
} vso_system_rtos_t;

/** @brief Shared portable client core state, render snapshots, and ping-pong strip buffers. */
typedef struct vso_system_core
{
    vso_client_state_t audio_state;
    vso_client_proto_t proto;
    vso_client_app_t   app;

    /* Static snapshot copy used by DisplayTask so state_mutex is never held across SPI DMA. */
    vso_client_state_t render_state;
    vso_client_diag_t  render_diag;

    /* 2 x 320 x 24 x 2 B = 30 KB ping-pong RGB565 DMA strip buffers. */
    uint16_t           strip_buf_a[VSO_UI_STRIP_PIXELS];
    uint16_t           strip_buf_b[VSO_UI_STRIP_PIXELS];
    volatile uint16_t  dirty_strips;
} vso_system_core_t;

/** @brief Root global object tree for the entire STM32F411CE client firmware. */
typedef struct vso_system
{
    vso_system_hal_t     hal;
    vso_system_devices_t devices;
    vso_system_rtos_t    rtos;
    vso_system_core_t    core;
} vso_system_t;

/** @brief The single global system object tree (instantiated once in `main.c`). */
extern vso_system_t g_vso_system;

/* ==== System Wiring & Runtime Helpers (All Take `vso_system_t *`) ======== */

/** @brief Configures clocks, RTOS objects, core state, LED, UART, encoders, and USB config. */
bool vso_system_init_pre_scheduler(vso_system_t *sys);

/** @brief Starts native USB-C CDC (real silicon) or binds USART1 RX task (Renode). */
bool vso_system_start_usb(vso_system_t *sys, TaskHandle_t rx_task);

/** @brief Initializes TIM2 PWM backlight and ST7789VW SPI+DMA display once scheduler is running. */
bool vso_system_init_display(vso_system_t *sys);

/** @brief Drives the board status LED on or off (respecting active-low polarity). */
void vso_system_set_status_led(const vso_system_t *sys, bool on);

/** @brief Returns current FreeRTOS uptime in milliseconds. */
uint32_t vso_system_now_ms(void);

/** @brief Atomically sets dirty UI strip bits and wakes `DisplayTask`. */
void vso_system_mark_dirty_strips(vso_system_t *sys, uint16_t mask);

/** @brief Atomically reads and clears dirty UI strip bits. */
uint16_t vso_system_take_dirty_strips(vso_system_t *sys);

/** @brief Atomically merges strip bits back into `dirty_strips` without waking `DisplayTask`. */
void vso_system_restore_dirty_strips(vso_system_t *sys, uint16_t mask);

/** @brief Writes a formatted timestamped debug log line over USART1 (real hardware only). */
void vso_system_debug_log(vso_system_t *sys, const char *fmt, ...);

/** @brief Polling debug log write safe during early boot or fatal fault handlers. */
void vso_system_debug_puts_polling(vso_system_t *sys, const char *msg);

/** @brief Logs fatal message over polling UART and halts with interrupts disabled. */
void vso_system_fatal_halt(vso_system_t *sys, const char *reason);
