/**
 * @file task_input.c
 * @ingroup vso_client_firmware
 * @brief FreeRTOS `InputTask` implementation (zero global references; uses `vso_system_t *`).
 */
#include "task_input.h"
#include "system_context.h"

#include <stddef.h>

static void dispatch_events(vso_system_t *sys, const vso_input_event_t *events, size_t count)
{
    for (size_t i = 0u; i < count; ++i)
    {
        if (xQueueSend(sys->rtos.input_queue, &events[i], 0u) == pdPASS &&
            sys->rtos.display_task != NULL)
        {
            (void)xTaskNotifyGive(sys->rtos.display_task);
        }
    }
}

void vso_task_input(void *pvParameters)
{
    vso_system_t *sys      = (vso_system_t *)pvParameters;
    TickType_t    lastWake = xTaskGetTickCount();
    vso_input_event_t events[4];

    for (;;)
    {
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(VSO_INPUT_POLL_PERIOD_MS));

        size_t n1 = vso_encoder_poll(&sys->devices.enc_nav, VSO_INPUT_POLL_PERIOD_MS, events, 4u);
        dispatch_events(sys, events, n1);

        size_t n2 = vso_encoder_poll(&sys->devices.enc_vol, VSO_INPUT_POLL_PERIOD_MS, events, 4u);
        dispatch_events(sys, events, n2);
    }
}
