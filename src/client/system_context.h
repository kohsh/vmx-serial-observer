/**
 * @file system_context.h
 * @ingroup vso_client_firmware
 * @brief Single global firmware object tree (`vso_system_t`) owning all opaque HAL objects,
 *        opaque OS handles, portable driver devices, and client core state.
 *
 * Exposes zero MCU vendor headers and zero RTOS kernel headers. Hardware (`vso::hal`) and
 * OS (`vso::os`) abstractions are cleanly separated into distinct subtrees.
 */
#pragma once

#include "board.h"

#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/client_core/client_ui.h>
#include <vso/drivers/backlight.h>
#include <vso/drivers/encoder.h>
#include <vso/drivers/serial_uart.h>
#include <vso/drivers/serial_usb.h>
#include <vso/drivers/st7789.h>
#include <vso/hal/gpio.h>
#include <vso/hal/pwm.h>
#include <vso/hal/quad_timer.h>
#include <vso/hal/spi.h>
#include <vso/hal/system.h>
#include <vso/hal/timebase.h>
#include <vso/hal/uart.h>
#include <vso/hal/usb_pcd.h>
#include <vso/os/os.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Task Sizing & Timing Constants (OS-independent relative priorities) == */
#define VSO_PROTO_TASK_STACK_WORDS      (640u)
#define VSO_INPUT_TASK_STACK_WORDS      (256u)
#define VSO_DISPLAY_TASK_STACK_WORDS    (640u)

#define VSO_PROTO_TASK_PRIORITY         (3u)
#define VSO_INPUT_TASK_PRIORITY         (2u)
#define VSO_DISPLAY_TASK_PRIORITY       (1u)

#define VSO_INPUT_QUEUE_LENGTH          (16u)
#define VSO_INPUT_POLL_PERIOD_MS        (10u)
#define VSO_DISPLAY_FRAME_PERIOD_MS     (25u) /* Up to 40 FPS */

/** @brief System-wide OS backend interface and shared synchronization/task handles. */
typedef struct vso_system_os
{
    vso_os_t        api;
    vso_os_mutex_t *state_mutex;
    vso_os_queue_t *input_queue;
    vso_os_task_t  *protocol_task;
    vso_os_task_t  *input_task;
    vso_os_task_t  *display_task;
} vso_system_os_t;

/** @brief Status LED device owning its GPIO HAL resource. */
typedef struct vso_board_led
{
    vso_hal_gpio_obj_t gpio;
    bool               active_low;
} vso_board_led_t;

/** @brief Backlight device owning its PWM HAL resource and portable driver state. */
typedef struct vso_board_backlight
{
    vso_hal_pwm_obj_t   pwm;
    vso_backlight_dev_t dev;
} vso_board_backlight_t;

/** @brief Display device owning its SPI+DMA/GPIO HAL resources and ST7789 driver state. */
typedef struct vso_board_display
{
    vso_hal_spi_obj_t  spi;
    vso_hal_gpio_obj_t cs;
    vso_hal_gpio_obj_t dc;
    vso_hal_gpio_obj_t rst;
    vso_st7789_dev_t   dev;
} vso_board_display_t;

/** @brief Rotary encoder device owning its quadrature timer/button HAL resources and driver. */
typedef struct vso_board_encoder
{
    vso_hal_quad_timer_obj_t timer;
    vso_hal_gpio_obj_t       button;
    vso_encoder_dev_t        dev;
} vso_board_encoder_t;

/** @brief UART serial device owning its UART HAL resource and portable driver state. */
typedef struct vso_board_uart
{
    vso_hal_uart_obj_t    hal;
    vso_serial_uart_dev_t dev;
} vso_board_uart_t;

/** @brief USB-C CDC serial device owning its USB PCD HAL resource and portable driver state. */
typedef struct vso_board_usb
{
    vso_hal_usb_pcd_obj_t pcd;
    vso_serial_usb_dev_t  dev;
} vso_board_usb_t;

/** @brief All connected board devices, each owning its own HAL resources and driver state. */
typedef struct vso_system_devices
{
    vso_board_led_t       status_led;
    vso_board_backlight_t backlight;
    vso_board_display_t   display;
    vso_board_encoder_t   enc_nav;
    vso_board_encoder_t   enc_vol;
    vso_board_uart_t      serial_uart;
    vso_board_usb_t       serial_usb;
} vso_system_devices_t;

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

/** @brief Root global object tree for the entire embedded client firmware. */
typedef struct vso_system
{
    const vso_board_config_t *board;     /**< Immutable hardware descriptor for active `VSO_BOARD`. */
    vso_hal_timebase_obj_t    timebase;  /**< System-wide 1 kHz hardware HAL tick timer. */
    vso_system_os_t           os;        /**< System-wide OS backend, shared IPC, and tasks. */
    vso_system_devices_t      devices;   /**< Connected devices (each owning its HAL + driver). */
    vso_system_core_t         core;      /**< Portable client core state & render buffers. */
} vso_system_t;

/** @brief The single global system object tree (instantiated once in `main.c`). */
extern vso_system_t g_vso_system;

/* ==== System Wiring & Runtime Helpers (All Take `vso_system_t *`) ======== */

/** @brief Configures clocks, OS primitives, core state, LED, UART, encoders, and USB config. */
bool vso_system_init_pre_scheduler(vso_system_t *sys);

/** @brief Starts native USB-C CDC (real silicon) or binds UART RX task (Renode). */
bool vso_system_start_usb(vso_system_t *sys, vso_os_task_t *rx_task);

/** @brief Initializes PWM backlight and ST7789VW SPI+DMA display once scheduler is running. */
bool vso_system_init_display(vso_system_t *sys);

/** @brief Drives the board status LED on or off (respecting active-low polarity). */
void vso_system_set_status_led(const vso_system_t *sys, bool on);

/** @brief Atomically sets dirty UI strip bits and wakes `DisplayTask`. */
void vso_system_mark_dirty_strips(vso_system_t *sys, uint16_t mask);

/** @brief Atomically reads and clears dirty UI strip bits. */
uint16_t vso_system_take_dirty_strips(vso_system_t *sys);

/** @brief Atomically merges strip bits back into `dirty_strips` without waking `DisplayTask`. */
void vso_system_restore_dirty_strips(vso_system_t *sys, uint16_t mask);

/** @brief Writes a formatted timestamped debug log line over UART (real hardware only). */
void vso_system_debug_log(vso_system_t *sys, const char *fmt, ...);

/** @brief Polling debug log write safe during early boot or fatal fault handlers. */
void vso_system_debug_puts_polling(vso_system_t *sys, const char *msg);

/** @brief Logs fatal message over polling UART and halts the CPU. */
void vso_system_fatal_halt(vso_system_t *sys, const char *reason);
