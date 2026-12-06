/**
 * @file client/main.c
 * @ingroup vso_client_firmware
 * @brief Embedded audio-mixer controller entry point (zero STM32 or FreeRTOS headers).
 *
 * Instantiates the single global object tree (`g_vso_system`), initializes hardware and
 * OS primitives through opaque interfaces, spawns the three decoupled tasks
 * (`task_protocol`, `task_input`, `task_display`), and starts the OS scheduler.
 */
#include "system_context.h"
#include "tasks/task_display.h"
#include "tasks/task_input.h"
#include "tasks/task_protocol.h"

#include <stdint.h>

/* ==== Single Global Firmware Object Tree ================================= */

vso_system_t g_vso_system = { 0 };

/* ==== Standard C & OS Fatal Hooks ======================================== */

int __io_putchar(int ch);

int __io_putchar(int ch)
{
    if (vso_serial_usb_is_present(&g_vso_system.devices.serial_usb))
    {
        uint8_t b = (uint8_t)ch;
        (void)vso_serial_uart_write(&g_vso_system.devices.serial_uart, &b, 1u);
    }
    return ch;
}

void vso_board_on_os_fatal(const char *reason)
{
    vso_system_fatal_halt(&g_vso_system, reason);
}

/* ==== Entry Point ======================================================== */

int main(void)
{
    if (!vso_hal_system_init())
    {
        vso_hal_system_halt();
    }

    if (!vso_system_init_pre_scheduler(&g_vso_system))
    {
        vso_system_fatal_halt(&g_vso_system, "\r\n[VSO][FATAL] System pre-scheduler init failed");
    }

    g_vso_system.os_handles.protocol_task = vso_hal_os_task_create(
        &g_vso_system.hal.os, vso_task_protocol, "proto",
        VSO_PROTO_TASK_STACK_WORDS, &g_vso_system, VSO_PROTO_TASK_PRIORITY);
    g_vso_system.os_handles.input_task = vso_hal_os_task_create(
        &g_vso_system.hal.os, vso_task_input, "input",
        VSO_INPUT_TASK_STACK_WORDS, &g_vso_system, VSO_INPUT_TASK_PRIORITY);
    g_vso_system.os_handles.display_task = vso_hal_os_task_create(
        &g_vso_system.hal.os, vso_task_display, "display",
        VSO_DISPLAY_TASK_STACK_WORDS, &g_vso_system, VSO_DISPLAY_TASK_PRIORITY);

    if (g_vso_system.os_handles.protocol_task == NULL ||
        g_vso_system.os_handles.input_task == NULL ||
        g_vso_system.os_handles.display_task == NULL)
    {
        vso_system_fatal_halt(&g_vso_system, "\r\n[VSO][FATAL] OS task creation failed");
    }

    vso_hal_os_start_scheduler(&g_vso_system.hal.os);

    vso_system_fatal_halt(&g_vso_system, "\r\n[VSO][FATAL] Scheduler returned");
    return 0;
}
