/**
 * @file system_context.h
 * @ingroup vso_client_firmware
 * @brief Single global firmware object tree (`vso_system_t`) owning all opaque HAL objects,
 *        opaque OS handles, portable driver devices, and client core state.
 *
 * Exposes zero MCU vendor headers and zero RTOS kernel headers. Hardware (`vso::client_hal`) and
 * OS (`vso::client_os`) abstractions are cleanly separated into distinct subtrees.
 */
#pragma once

#include "board.h"

#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/client_core/client_ui.h>
#include <vso/drivers/backlight.h>
#include <vso/drivers/encoder.h>
#include <vso/drivers/led.h>
#include <vso/drivers/serial_uart.h>
#include <vso/drivers/serial_usb.h>
#include <vso/drivers/st7789.h>
#include <vso/client_hal/timebase.h>
#include <vso/client_os/os.h>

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

/** @brief All connected driver devices (each device owns its own HAL resources internally). */
typedef struct vso_system_devices
{
    vso_led_dev_t         status_led;
    vso_backlight_dev_t   backlight;
    vso_st7789_dev_t      display;
    vso_encoder_dev_t     enc_nav;
    vso_encoder_dev_t     enc_vol;
    vso_serial_uart_dev_t serial_uart;
    vso_serial_usb_dev_t  serial_usb;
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
void vso_system_set_status_led(vso_system_t *sys, bool on);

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
