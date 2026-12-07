/**
 * @file task_input.c
 * @ingroup vso_client_firmware
 * @brief `InputTask` implementation (zero globals, zero MCU/RTOS vendor
 *        headers).
 */

/* ==== Application Includes ================================================ */
#include "task_input.h"
#include "system_context.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <stdint.h>

/* ==== Forward Declarations ================================================ */

static void s_sendInputEvent(vsoSystem_t *pSys, const vsoInputEvent_t *pEv);
static void s_dispatchEncoderEvents(vsoSystem_t             *pSys,
                                    const vsoEncoderEvent_t *pEvents,
                                    size_t                   count,
                                    vsoInputEventKind_t      rotateKind,
                                    vsoInputEventKind_t      shortPressKind,
                                    vsoInputEventKind_t      longPressKind);

/* ==== Public Function Implementations ===================================== */

void vsoTaskInput(void *pArg)
{
    vsoSystem_t      *pSys       = (vsoSystem_t *)pArg;
    uint32_t          lastWakeMs = vsoOsNowMs(&pSys->os.api);
    vsoEncoderEvent_t events[4];

    for (;;)
    {
        vsoOsDelayUntilMs(&pSys->os.api, &lastWakeMs, VSO_INPUT_POLL_PERIOD_MS);

        size_t navCount = vsoEncoderPoll(&pSys->devices.encNav,
                                         VSO_INPUT_POLL_PERIOD_MS, events, 4U);
        s_dispatchEncoderEvents(pSys, events, navCount, VSO_INPUT_NAV_DELTA,
                                VSO_INPUT_MODE_PRESS,
                                VSO_INPUT_MODE_LONG_PRESS);

        size_t volCount = vsoEncoderPoll(&pSys->devices.encVol,
                                         VSO_INPUT_POLL_PERIOD_MS, events, 4U);
        s_dispatchEncoderEvents(pSys, events, volCount, VSO_INPUT_VOL_DELTA,
                                VSO_INPUT_MUTE_PRESS, VSO_INPUT_NONE);
    }
}

/* ==== Static Function Implementations ===================================== */

static void s_sendInputEvent(vsoSystem_t *pSys, const vsoInputEvent_t *pEv)
{
    if (pEv->kind == VSO_INPUT_NONE)
    {
        return;
    }
    if (vsoOsQueueSend(&pSys->os.api, pSys->os.pInputQueue, pEv, 0U))
    {
        vsoOsTaskNotifyGive(&pSys->os.api, pSys->os.pDisplayTask);
    }
}

static void s_dispatchEncoderEvents(vsoSystem_t             *pSys,
                                    const vsoEncoderEvent_t *pEvents,
                                    size_t                   count,
                                    vsoInputEventKind_t      rotateKind,
                                    vsoInputEventKind_t      shortPressKind,
                                    vsoInputEventKind_t      longPressKind)
{
    for (size_t i = 0U; i < count; ++i)
    {
        vsoInputEvent_t appEv = {.kind = VSO_INPUT_NONE, .delta = 0};
        switch (pEvents[i].kind)
        {
            case VSO_ENCODER_EVENT_ROTATE:
                appEv.kind  = rotateKind;
                appEv.delta = pEvents[i].delta;
                break;
            case VSO_ENCODER_EVENT_SHORT_PRESS:
                appEv.kind = shortPressKind;
                break;
            case VSO_ENCODER_EVENT_LONG_PRESS:
                appEv.kind = longPressKind;
                break;
            default: break;
        }
        s_sendInputEvent(pSys, &appEv);
    }
}
