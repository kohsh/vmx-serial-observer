/**
 * @file system_context.h
 * @ingroup vso_client_firmware
 * @brief Single global firmware object tree (`vsoSystem_t`) owning all opaque
 *        HAL objects, opaque OS handles, portable driver devices, and client
 *        core state.
 *
 * Exposes zero MCU vendor headers and zero RTOS kernel headers. Hardware
 * (`vso::client_hal`) and OS (`vso::client_os`) abstractions are cleanly
 * separated into distinct subtrees.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "board.h"

/* ==== Library Includes ==================================================== */
#include <vso/board/spec.h>
#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/client_core/client_ui.h>
#include <vso/client_hal/timebase.h>
#include <vso/client_os/os.h>
#include <vso/drivers/backlight.h>
#include <vso/drivers/encoder.h>
#include <vso/drivers/led.h>
#include <vso/drivers/serial_uart.h>
#include <vso/drivers/serial_usb.h>
#include <vso/drivers/st7789.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Defines ============================================================= */

/** @name Task Sizing & Timing Constants (OS-independent relative priorities)
 * @{ */
#define VSO_PROTO_TASK_STACK_WORDS   (640U)
#define VSO_INPUT_TASK_STACK_WORDS   (256U)
#define VSO_DISPLAY_TASK_STACK_WORDS (640U)

#define VSO_PROTO_TASK_PRIORITY   (3U)
#define VSO_INPUT_TASK_PRIORITY   (2U)
#define VSO_DISPLAY_TASK_PRIORITY (1U)

#define VSO_INPUT_QUEUE_LENGTH      (16U)
#define VSO_INPUT_POLL_PERIOD_MS    (10U)
#define VSO_DISPLAY_FRAME_PERIOD_MS (25U) /* Up to 40 FPS */
/** @} */

/* ==== Types =============================================================== */

/**
 * @brief System-wide OS backend interface and shared synchronization/task
 *        handles.
 */
typedef struct vsoSystemOs
{
    vsoOs_t       api;
    vsoOsMutex_t *pStateMutex;
    vsoOsQueue_t *pInputQueue;
    vsoOsTask_t  *pProtocolTask;
    vsoOsTask_t  *pInputTask;
    vsoOsTask_t  *pDisplayTask;
} vsoSystemOs_t;

/**
 * @brief All connected driver devices (each device owns its own HAL resources
 *        internally).
 */
typedef struct vsoSystemDevices
{
    vsoLedDev_t        statusLed;
    vsoBacklightDev_t  backlight;
    vsoSt7789Dev_t     display;
    vsoEncoderDev_t    encNav;
    vsoEncoderDev_t    encVol;
    vsoSerialUartDev_t serialUart;
    vsoSerialUsbDev_t  serialUsb;
} vsoSystemDevices_t;

/**
 * @brief Shared portable client core state, render snapshots, and ping-pong
 *        strip buffers.
 */
typedef struct vsoSystemCore
{
    vsoClientState_t audioState;
    vsoClientProto_t proto;
    vsoClientApp_t   app;

    /*
     * Static snapshot copy used by DisplayTask so pStateMutex is never held
     * across SPI DMA.
     */
    vsoClientState_t renderState;
    vsoClientDiag_t  renderDiag;

    /*
     * Ping-pong RGB565 DMA strip buffers sized by the board spec
     * (2 x 320 x 24 x 2 B = 30 KB on the Black Pill).
     */
    uint16_t          stripBufA[VSO_BOARD_DISPLAY_STRIP_PIXELS];
    uint16_t          stripBufB[VSO_BOARD_DISPLAY_STRIP_PIXELS];
    volatile uint32_t dirtyStrips;

    /** @brief Board panel geometry the UI layout is computed from. */
    vsoUiDisplaySpec_t display;
} vsoSystemCore_t;

/** @brief Root global object tree for the entire embedded client firmware. */
typedef struct vsoSystem
{
    /** @brief Immutable hardware descriptor for active `VSO_BOARD`. */
    const vsoBoardConfig_t *pBoard;
    /** @brief System-wide 1 kHz hardware HAL tick timer. */
    vsoHalTimebaseObj_t timebase;
    /** @brief System-wide OS backend, shared IPC, and tasks. */
    vsoSystemOs_t os;
    /** @brief Connected devices (each owning its HAL + driver). */
    vsoSystemDevices_t devices;
    /** @brief Portable client core state & render buffers. */
    vsoSystemCore_t core;
} vsoSystem_t;

/* ==== Global Variables ==================================================== */

/**
 * @brief The single global system object tree (instantiated once in `main.c`).
 */
extern vsoSystem_t gVsoSystem;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Configures clocks, OS primitives, core state, LED, UART, encoders, and
 *        USB config.
 */
bool vsoSystemInitPreScheduler(vsoSystem_t *pSys);

/**
 * @brief Starts native USB-C CDC (real silicon) or binds UART RX task (Renode).
 */
bool vsoSystemStartUsb(vsoSystem_t *pSys, vsoOsTask_t *pRxTask);

/**
 * @brief Initializes PWM backlight and ST7789VW SPI+DMA display once scheduler
 *        is running.
 */
bool vsoSystemInitDisplay(vsoSystem_t *pSys);

/**
 * @brief Drives the board status LED on or off (respecting active-low
 *        polarity).
 */
void vsoSystemSetStatusLed(vsoSystem_t *pSys, bool bOn);

/** @brief Atomically sets dirty UI strip bits and wakes `DisplayTask`. */
void vsoSystemMarkDirtyStrips(vsoSystem_t *pSys, uint32_t mask);

/** @brief Atomically reads and clears dirty UI strip bits. */
uint32_t vsoSystemTakeDirtyStrips(vsoSystem_t *pSys);

/**
 * @brief Atomically merges strip bits back into `dirtyStrips` without waking
 *        `DisplayTask`.
 */
void vsoSystemRestoreDirtyStrips(vsoSystem_t *pSys, uint32_t mask);

/** @brief Mask with one bit per strip of the board panel. */
uint32_t vsoSystemAllStrips(const vsoSystem_t *pSys);

/**
 * @brief Writes a formatted timestamped debug log line over UART (real hardware
 *        only).
 */
void vsoSystemDebugLog(vsoSystem_t *pSys, const char *pFmt, ...);

/**
 * @brief Polling debug log write safe during early boot or fatal fault
 *        handlers.
 */
void vsoSystemDebugPutsPolling(vsoSystem_t *pSys, const char *pMsg);

/** @brief Logs fatal message over polling UART and halts the CPU. */
void vsoSystemFatalHalt(vsoSystem_t *pSys, const char *pReason);
