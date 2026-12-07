/**
 * @file task_input.c
 * @ingroup vso_client_firmware
 * @brief `InputTask` implementation (zero globals, zero MCU/RTOS vendor headers).
 */
#include "task_input.h"
#include "system_context.h"

#include <stddef.h>
#include <stdint.h>

static void dispatch_events(vso_system_t *sys, const vso_input_event_t *events, size_t count)
{
    for (size_t i = 0u; i < count; ++i)
    {
        if (vso_os_queue_send(&sys->os.api, sys->os.input_queue, &events[i], 0u))
        {
            vso_os_task_notify_give(&sys->os.api, sys->os.display_task);
        }
    }
}

void vso_task_input(void *pvParameters)
{
    vso_system_t     *sys      = (vso_system_t *)pvParameters;
    uint32_t          lastWake = vso_os_now_ms(&sys->os.api);
    vso_input_event_t events[4];

    for (;;)
    {
        vso_os_delay_until_ms(&sys->os.api, &lastWake, VSO_INPUT_POLL_PERIOD_MS);

        size_t n1 = vso_encoder_poll(&sys->devices.enc_nav.dev, VSO_INPUT_POLL_PERIOD_MS, events, 4u);
        dispatch_events(sys, events, n1);

        size_t n2 = vso_encoder_poll(&sys->devices.enc_vol.dev, VSO_INPUT_POLL_PERIOD_MS, events, 4u);
        dispatch_events(sys, events, n2);
    }
}
