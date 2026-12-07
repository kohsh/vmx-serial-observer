/**
 * @file task_input.c
 * @ingroup vso_client_firmware
 * @brief `InputTask` implementation (zero globals, zero MCU/RTOS vendor headers).
 */
#include "task_input.h"
#include "system_context.h"

#include <stddef.h>
#include <stdint.h>

static void send_input_event(vso_system_t *sys, const vso_input_event_t *ev)
{
    if (ev->kind == VSO_INPUT_NONE)
    {
        return;
    }
    if (vso_os_queue_send(&sys->os.api, sys->os.input_queue, ev, 0u))
    {
        vso_os_task_notify_give(&sys->os.api, sys->os.display_task);
    }
}

static void dispatch_encoder_events(
    vso_system_t              *sys,
    const vso_encoder_event_t *events,
    size_t                     count,
    vso_input_event_kind_t     rotate_kind,
    vso_input_event_kind_t     short_press_kind,
    vso_input_event_kind_t     long_press_kind)
{
    for (size_t i = 0u; i < count; ++i)
    {
        vso_input_event_t app_ev = { .kind = VSO_INPUT_NONE, .delta = 0 };
        switch (events[i].kind)
        {
            case VSO_ENCODER_EVENT_ROTATE:
                app_ev.kind  = rotate_kind;
                app_ev.delta = events[i].delta;
                break;
            case VSO_ENCODER_EVENT_SHORT_PRESS:
                app_ev.kind = short_press_kind;
                break;
            case VSO_ENCODER_EVENT_LONG_PRESS:
                app_ev.kind = long_press_kind;
                break;
            default:
                break;
        }
        send_input_event(sys, &app_ev);
    }
}

void vso_task_input(void *pvParameters)
{
    vso_system_t       *sys      = (vso_system_t *)pvParameters;
    uint32_t            lastWake = vso_os_now_ms(&sys->os.api);
    vso_encoder_event_t events[4];

    for (;;)
    {
        vso_os_delay_until_ms(&sys->os.api, &lastWake, VSO_INPUT_POLL_PERIOD_MS);

        size_t n1 = vso_encoder_poll(&sys->devices.enc_nav.dev, VSO_INPUT_POLL_PERIOD_MS, events, 4u);
        dispatch_encoder_events(
            sys,
            events,
            n1,
            VSO_INPUT_NAV_DELTA,
            VSO_INPUT_MODE_PRESS,
            VSO_INPUT_MODE_LONG_PRESS);

        size_t n2 = vso_encoder_poll(&sys->devices.enc_vol.dev, VSO_INPUT_POLL_PERIOD_MS, events, 4u);
        dispatch_encoder_events(
            sys,
            events,
            n2,
            VSO_INPUT_VOL_DELTA,
            VSO_INPUT_MUTE_PRESS,
            VSO_INPUT_NONE);
    }
}
