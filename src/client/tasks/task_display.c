/**
 * @file task_display.c
 * @ingroup vso_client_firmware
 * @brief `DisplayTask` implementation (zero globals, zero MCU/RTOS vendor
 *        headers).
 */

/* ==== Application Includes ================================================ */
#include "task_display.h"
#include "system_context.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Forward Declarations ================================================ */

static void s_lcdFlushAdapter(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pPixels,
    void           *pUserData
);
static bool
s_drainInputEvents(vsoSystem_t *pSys, uint32_t nowMs, uint32_t *pDirty);
static void s_renderDirtyStrips(
    vsoSystem_t         *pSys,
    const vsoUiTarget_t *pTarget,
    uint32_t             dirty
);

/* ==== Public Function Implementations ===================================== */

void
vsoTaskDisplay
(
    void *pArg
)
{
    vsoSystem_t *pSys = (vsoSystem_t *)pArg;

    /*
     * Initialize PWM backlight and ST7789VW once OS scheduler & timers are
     * live.
     */
    (void)vsoSystemInitDisplay(pSys);

    const vsoUiTarget_t uiTarget = {
        .display    = pSys->core.display,
        .pStripBufA = pSys->core.stripBufA,
        .pStripBufB = pSys->core.stripBufB,
        .pFlushFn   = s_lcdFlushAdapter,
        .pUserData  = &pSys->devices.display,
    };

    uint32_t lastTickMs   = vsoOsNowMs(&pSys->os.api);
    uint32_t lastDiagMs   = lastTickMs;
    uint32_t lastRenderMs = lastTickMs;

    const uint32_t allStrips = vsoSystemAllStrips(pSys);
    vsoSystemMarkDirtyStrips(pSys, allStrips);

    for (;;)
    {
        (void)vsoOsTaskNotifyTake(&pSys->os.api, VSO_DISPLAY_FRAME_PERIOD_MS);

        uint32_t nowMs = vsoOsNowMs(&pSys->os.api);
        uint32_t dtMs  = nowMs - lastTickMs;
        lastTickMs     = nowMs;

        uint32_t dirty        = vsoSystemTakeDirtyStrips(pSys);
        bool     bUrgentInput = s_drainInputEvents(pSys, nowMs, &dirty);

        /*
         * Rate-limit peak-only redraws to ~20 FPS while keeping user inputs
         * instantaneous. "Peak-only" means every dirty strip is a peak strip
         * of the current mode; on panels with coarse strips that can be all
         * of them, so this must not test against allStrips. Only this task
         * changes app.mode (via s_drainInputEvents()), so no lock is needed.
         */
        const uint32_t peakStrips =
            vsoUiPeakDirtyMask(pSys->core.app.mode, &pSys->core.display);
        const bool bPeakOnly = (dirty != 0U) && ((dirty & ~peakStrips) == 0U);
        if (!bUrgentInput && bPeakOnly && (nowMs - lastRenderMs) < 50U)
        {
            vsoSystemRestoreDirtyStrips(pSys, dirty);
            continue;
        }

        /*
         * Advance peak-hold ballistics and refresh Diagnostics page
         * periodically.
         */
        if (vsoOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VSO_OS_WAIT_FOREVER
            ))
        {
            vsoClientAppSyncScroll(&pSys->core.app, &pSys->core.audioState);
            if (vsoClientStateTickPeaks(&pSys->core.audioState, dtMs))
            {
                dirty |= vsoUiPeakDirtyMask(
                    pSys->core.app.mode, &pSys->core.display
                );
            }
            if (pSys->core.app.mode == VSO_APP_MODE_DIAGNOSTICS &&
                (nowMs - lastDiagMs) >= 250U)
            {
                lastDiagMs = nowMs;
                dirty      = allStrips;
            }

            if (dirty != 0U)
            {
                pSys->core.renderState = pSys->core.audioState;
                vsoClientProtoGetDiag(
                    &pSys->core.proto, &pSys->core.renderDiag
                );
            }
            vsoOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }

        if (dirty != 0U)
        {
            s_renderDirtyStrips(pSys, &uiTarget, dirty);
            lastRenderMs = nowMs;
        }
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_lcdFlushAdapter
(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pPixels,
    void           *pUserData
)
{
    vsoSt7789Dev_t *pLcd = (vsoSt7789Dev_t *)pUserData;
    /*
     * Strip buffers are exclusively owned by DisplayTask; in-place byte-swap is
     * safe.
     */
    vsoSt7789FlushRect(pLcd, x0, y0, x1, y1, (uint16_t *)(uintptr_t)pPixels);
}

static bool
s_drainInputEvents
(
    vsoSystem_t *pSys,
    uint32_t     nowMs,
    uint32_t    *pDirty
)
{
    bool            bUrgentInput = false;
    vsoInputEvent_t ev;

    /* Drain all pending encoder/button events and apply under mutex. */
    while (vsoOsQueueReceive(&pSys->os.api, pSys->os.pInputQueue, &ev, 0U))
    {
        vsoClientAppActions_t act = {0};
        if (vsoOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VSO_OS_WAIT_FOREVER
            ))
        {
            act = vsoClientAppHandleInput(
                &pSys->core.app, &pSys->core.proto, &ev, nowMs
            );
            vsoOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }
        if (act.bBacklightChanged)
        {
            vsoBacklightSet(
                &pSys->devices.backlight, act.effectiveBacklightPct
            );
        }
        if (act.bFullRedraw || act.bUiDirty)
        {
            *pDirty      = vsoSystemAllStrips(pSys);
            bUrgentInput = true;
        }
    }

    return bUrgentInput;
}

static void
s_renderDirtyStrips
(
    vsoSystem_t         *pSys,
    const vsoUiTarget_t *pTarget,
    uint32_t             dirty
)
{
    /*
     * Populate live OS telemetry via portable OS interface before rendering.
     */
    vsoOsHeapStats_t heap = {0};
    vsoOsGetHeapStats(&pSys->os.api, &heap);

    pSys->core.renderDiag.rtosFreeHeapBytes = heap.freeBytes;
    pSys->core.renderDiag.rtosMinHeapBytes  = heap.minEverFreeBytes;
    pSys->core.renderDiag.rtosProtoStackHwm =
        (pSys->os.pProtocolTask != NULL)
            ? vsoOsGetTaskStackHwm(&pSys->os.api, pSys->os.pProtocolTask)
            : 0U;
    pSys->core.renderDiag.rtosInputStackHwm =
        (pSys->os.pInputTask != NULL)
            ? vsoOsGetTaskStackHwm(&pSys->os.api, pSys->os.pInputTask)
            : 0U;
    pSys->core.renderDiag.rtosDisplayStackHwm =
        vsoOsGetTaskStackHwm(&pSys->os.api, NULL);
    pSys->core.renderDiag.pBoardName =
        (pSys->pBoard != NULL) ? pSys->pBoard->pName : NULL;

    (void)vsoUiRender(
        pTarget, &pSys->core.app, &pSys->core.renderState,
        &pSys->core.renderDiag, dirty
    );
    vsoSt7789WaitIdle(&pSys->devices.display);
}
