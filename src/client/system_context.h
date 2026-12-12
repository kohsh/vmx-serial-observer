/**
 * @file system_context.h
 * @ingroup vmxdeck_client_firmware
 * @brief Single global firmware object tree (`vmxDeckSystem_t`) owning all opaque
 *        HAL objects, opaque OS handles, portable driver devices, and client
 *        core state.
 *
 * Exposes zero MCU vendor headers and zero RTOS kernel headers. Hardware
 * (`vmxdeck::client_hal`) and OS (`vmxdeck::client_os`) abstractions are cleanly
 * separated into distinct subtrees.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "board.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/board/spec.h>
#include <vmxdeck/client_core/client_app.h>
#include <vmxdeck/client_core/client_proto.h>
#include <vmxdeck/client_core/client_state.h>
#include <vmxdeck/client_core/client_ui.h>
#include <vmxdeck/client_hal/timebase.h>
#include <vmxdeck/client_os/os.h>
#include <vmxdeck/drivers/backlight.h>
#include <vmxdeck/drivers/encoder.h>
#include <vmxdeck/drivers/led.h>
#include <vmxdeck/drivers/serial_uart.h>
#include <vmxdeck/drivers/serial_usb.h>
#include <vmxdeck/drivers/st7789.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Defines ============================================================= */

/** @name Task Sizing & Timing Constants (OS-independent relative priorities)
 * @{ */
#define VMXDECK_PROTO_TASK_STACK_WORDS   (640U)
#define VMXDECK_INPUT_TASK_STACK_WORDS   (256U)
#define VMXDECK_DISPLAY_TASK_STACK_WORDS (640U)

#define VMXDECK_PROTO_TASK_PRIORITY   (3U)
#define VMXDECK_INPUT_TASK_PRIORITY   (2U)
#define VMXDECK_DISPLAY_TASK_PRIORITY (1U)

#define VMXDECK_INPUT_QUEUE_LENGTH      (16U)
#define VMXDECK_INPUT_POLL_PERIOD_MS    (10U)
#define VMXDECK_DISPLAY_FRAME_PERIOD_MS (25U) /* Up to 40 FPS */
/** @} */

/* ==== Types =============================================================== */

/**
 * @brief System-wide OS backend interface and shared synchronization/task
 *        handles.
 */
typedef struct vmxDeckSystemOs
{
    vmxDeckOs_t       api;
    vmxDeckOsMutex_t *pStateMutex;
    vmxDeckOsQueue_t *pInputQueue;
    vmxDeckOsTask_t  *pProtocolTask;
    vmxDeckOsTask_t  *pInputTask;
    vmxDeckOsTask_t  *pDisplayTask;
} vmxDeckSystemOs_t;

/**
 * @brief All connected driver devices (each device owns its own HAL resources
 *        internally).
 */
typedef struct vmxDeckSystemDevices
{
    vmxDeckLedDev_t        statusLed;
    vmxDeckBacklightDev_t  backlight;
    vmxDeckSt7789Dev_t     display;
    vmxDeckEncoderDev_t    encNav;
    vmxDeckEncoderDev_t    encVol;
    vmxDeckSerialUartDev_t serialUart;
    vmxDeckSerialUsbDev_t  serialUsb;
} vmxDeckSystemDevices_t;

/**
 * @brief Shared portable client core state, render snapshots, and ping-pong
 *        strip buffers.
 */
typedef struct vmxDeckSystemCore
{
    vmxDeckClientState_t audioState;
    vmxDeckClientProto_t proto;
    vmxDeckClientApp_t   app;

    /*
     * Static snapshot copy used by DisplayTask so pStateMutex is never held
     * across SPI DMA.
     */
    vmxDeckClientState_t renderState;
    vmxDeckClientDiag_t  renderDiag;

    /*
     * Ping-pong RGB565 DMA strip buffers sized by the board spec
     * (2 x 320 x 24 x 2 B = 30 KB on the Black Pill).
     */
    uint16_t          stripBufA[VMXDECK_BOARD_DISPLAY_STRIP_PIXELS];
    uint16_t          stripBufB[VMXDECK_BOARD_DISPLAY_STRIP_PIXELS];
    volatile uint32_t dirtyStrips;

    /** @brief Board panel geometry the UI layout is computed from. */
    vmxDeckUiDisplaySpec_t display;
} vmxDeckSystemCore_t;

/** @brief Root global object tree for the entire embedded client firmware. */
typedef struct vmxDeckSystem
{
    /** @brief Immutable hardware descriptor for active `VMXDECK_BOARD`. */
    const vmxDeckBoardConfig_t *pBoard;
    /** @brief System-wide 1 kHz hardware HAL tick timer. */
    vmxDeckHalTimebaseObj_t timebase;
    /** @brief System-wide OS backend, shared IPC, and tasks. */
    vmxDeckSystemOs_t os;
    /** @brief Connected devices (each owning its HAL + driver). */
    vmxDeckSystemDevices_t devices;
    /** @brief Portable client core state & render buffers. */
    vmxDeckSystemCore_t core;
} vmxDeckSystem_t;

/* ==== Global Variables ==================================================== */

/**
 * @brief The single global system object tree (instantiated once in `main.c`).
 */
extern vmxDeckSystem_t gVmxDeckSystem;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Configures clocks, OS primitives, core state, LED, UART, encoders, and
 *        USB config.
 */
bool vmxDeckSystemInitPreScheduler(vmxDeckSystem_t *pSys);

/**
 * @brief Starts native USB-C CDC (real silicon) or binds UART RX task (Renode).
 */
bool vmxDeckSystemStartUsb(vmxDeckSystem_t *pSys, vmxDeckOsTask_t *pRxTask);

/**
 * @brief Initializes PWM backlight and ST7789VW SPI+DMA display once scheduler
 *        is running.
 */
bool vmxDeckSystemInitDisplay(vmxDeckSystem_t *pSys);

/**
 * @brief Drives the board status LED on or off (respecting active-low
 *        polarity).
 */
void vmxDeckSystemSetStatusLed(vmxDeckSystem_t *pSys, bool bOn);

/** @brief Atomically sets dirty UI strip bits and wakes `DisplayTask`. */
void vmxDeckSystemMarkDirtyStrips(vmxDeckSystem_t *pSys, uint32_t mask);

/** @brief Atomically reads and clears dirty UI strip bits. */
uint32_t vmxDeckSystemTakeDirtyStrips(vmxDeckSystem_t *pSys);

/**
 * @brief Atomically merges strip bits back into `dirtyStrips` without waking
 *        `DisplayTask`.
 */
void vmxDeckSystemRestoreDirtyStrips(vmxDeckSystem_t *pSys, uint32_t mask);

/** @brief Mask with one bit per strip of the board panel. */
uint32_t vmxDeckSystemAllStrips(const vmxDeckSystem_t *pSys);

/**
 * @brief Writes a formatted timestamped debug log line over UART (real hardware
 *        only).
 */
void vmxDeckSystemDebugLog(vmxDeckSystem_t *pSys, const char *pFmt, ...);

/**
 * @brief Polling debug log write safe during early boot or fatal fault
 *        handlers.
 */
void vmxDeckSystemDebugPutsPolling(vmxDeckSystem_t *pSys, const char *pMsg);

/** @brief Logs fatal message over polling UART and halts the CPU. */
void vmxDeckSystemFatalHalt(vmxDeckSystem_t *pSys, const char *pReason);
