/**
 * @file client/main.c
 * @ingroup vso_client_firmware
 * @brief STM32F411CE FreeRTOS embedded audio-mixer controller entry point.
 *
 * Instantiates the single global firmware object tree (`g_vso_system`), runs board
 * initialization via `vso_system_init_pre_scheduler(&g_vso_system)`, and launches the
 * three decoupled FreeRTOS tasks (`task_protocol`, `task_input`, `task_display`), each
 * receiving `&g_vso_system` via `pvParameters`.
 */
#include "system_context.h"
#include "tasks/task_display.h"
#include "tasks/task_input.h"
#include "tasks/task_protocol.h"

#include <stm32f4xx_hal.h>
#include <FreeRTOS.h>
#include <task.h>

#include <stdint.h>

/* ==== Single Global Firmware Object Tree ================================= */

vso_system_t g_vso_system = { 0 };

/* ==== Standard C & FreeRTOS Runtime Hooks ================================ */

int __io_putchar(int ch)
{
    if (vso_serial_usb_is_present(&g_vso_system.devices.serial_usb))
    {
        uint8_t b = (uint8_t)ch;
        (void)vso_serial_uart_write(&g_vso_system.devices.serial_uart, &b, 1u);
    }
    return ch;
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    vso_system_debug_puts_polling(&g_vso_system, "\r\n[VSO][FATAL] Stack overflow in task: ");
    vso_system_debug_puts_polling(&g_vso_system, pcTaskName != NULL ? pcTaskName : "?");
    vso_system_fatal_halt(&g_vso_system, "\r\n");
}

void vApplicationMallocFailedHook(void)
{
    vso_system_fatal_halt(&g_vso_system, "\r\n[VSO][FATAL] FreeRTOS heap allocation failed");
}

/* ==== Entry Point ======================================================== */

int main(void)
{
    HAL_Init();

    if (!vso_system_init_pre_scheduler(&g_vso_system))
    {
        vso_system_fatal_halt(&g_vso_system, "\r\n[VSO][FATAL] System pre-scheduler init failed");
    }

    if (xTaskCreate(vso_task_protocol, "proto", VSO_PROTO_TASK_STACK_WORDS, &g_vso_system,
                    VSO_PROTO_TASK_PRIORITY, &g_vso_system.rtos.protocol_task) != pdPASS ||
        xTaskCreate(vso_task_input, "input", VSO_INPUT_TASK_STACK_WORDS, &g_vso_system,
                    VSO_INPUT_TASK_PRIORITY, &g_vso_system.rtos.input_task) != pdPASS ||
        xTaskCreate(vso_task_display, "display", VSO_DISPLAY_TASK_STACK_WORDS, &g_vso_system,
                    VSO_DISPLAY_TASK_PRIORITY, &g_vso_system.rtos.display_task) != pdPASS)
    {
        vso_system_fatal_halt(&g_vso_system, "\r\n[VSO][FATAL] FreeRTOS task creation failed");
    }

    vTaskStartScheduler();

    vso_system_fatal_halt(&g_vso_system, "\r\n[VSO][FATAL] Scheduler returned");
    return 0;
}
