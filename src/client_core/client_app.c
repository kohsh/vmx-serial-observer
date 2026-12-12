/**
 * @file client_app.c
 * @brief Implementation of the embedded client application mode and input
 *        controller.
 */

/* ==== Application Includes ================================================ */

#include <vmxdeck/client_core/client_app.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Defines ============================================================= */

/* Viewport of the 320x240 reference layout. */
#define DEFAULT_LIST_VISIBLE_ROWS  (5U)
#define DEFAULT_FADER_VISIBLE_COLS (4U)

/* ==== Internal Constants ================================================== */

static const uint16_t peakPeriodOptions[] = {20U, 50U, 100U, 0U};
static const uint8_t  volStepOptions[]    = {1U, 2U, 5U};

/* ==== Forward Declarations ================================================ */

static uint8_t s_clampU8Add(uint8_t val, int32_t delta, uint8_t lo, uint8_t hi);
static void    s_adjustSelectedVolume(
    const vmxDeckClientApp_t  *pApp,
    vmxDeckClientProto_t      *pProto,
    int32_t                    detentDelta,
    uint32_t                   nowMs,
    vmxDeckClientAppActions_t *pActions
);
static void s_toggleSelectedMute(
    vmxDeckClientProto_t      *pProto,
    vmxDeckClientAppActions_t *pActions
);
static void s_handleSettingsVolDelta(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    int32_t                    delta,
    vmxDeckClientAppActions_t *pActions
);
static void s_handleMixerModeInput(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    const vmxDeckInputEvent_t *pEvent,
    uint32_t                   nowMs,
    vmxDeckClientAppActions_t *pActions
);
static void s_handleSettingsModeInput(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    const vmxDeckInputEvent_t *pEvent,
    vmxDeckClientAppActions_t *pActions
);
static void s_handleDiagModeInput(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    const vmxDeckInputEvent_t *pEvent,
    uint32_t                   nowMs,
    vmxDeckClientAppActions_t *pActions
);

/* ==== Public Function Implementations ===================================== */

void
vmxDeckClientAppInit
(
    vmxDeckClientApp_t *pApp
)
{
    if (pApp == NULL)
    {
        return;
    }
    memset(pApp, 0, sizeof(*pApp));
    pApp->mode                   = VMXDECK_APP_MODE_MIXER_LIST;
    pApp->settings.peakPeriodIdx = 1U;   /* 50 ms (20 Hz) */
    pApp->settings.volStepIdx    = 1U;   /* 2% per detent */
    pApp->settings.backlightPct  = 100U; /* Full brightness */
    pApp->listVisibleRows        = DEFAULT_LIST_VISIBLE_ROWS;
    pApp->faderVisibleCols       = DEFAULT_FADER_VISIBLE_COLS;
}

void
vmxDeckClientAppSetViewport
(
    vmxDeckClientApp_t *pApp,
    uint8_t             listRows,
    uint8_t             faderCols
)
{
    if (pApp == NULL)
    {
        return;
    }
    if (listRows != 0U)
    {
        pApp->listVisibleRows = listRows;
    }
    if (faderCols != 0U)
    {
        pApp->faderVisibleCols = faderCols;
    }
}

uint16_t
vmxDeckClientAppPeakPeriodMs
(
    const vmxDeckClientApp_t *pApp
)
{
    if (pApp == NULL)
    {
        return VMXDECK_CLIENT_DEFAULT_PEAK_MS;
    }
    uint8_t idx = pApp->settings.peakPeriodIdx;
    if (idx >=
        (uint8_t)(sizeof(peakPeriodOptions) / sizeof(peakPeriodOptions[0])))
    {
        idx = 1U;
    }
    return peakPeriodOptions[idx];
}

uint8_t
vmxDeckClientAppVolStepPct
(
    const vmxDeckClientApp_t *pApp
)
{
    if (pApp == NULL)
    {
        return 2U;
    }
    uint8_t idx = pApp->settings.volStepIdx;
    if (idx >= (uint8_t)(sizeof(volStepOptions) / sizeof(volStepOptions[0])))
    {
        idx = 1U;
    }
    return volStepOptions[idx];
}

uint8_t
vmxDeckClientAppEffectiveBacklight
(
    const vmxDeckClientApp_t *pApp
)
{
    if ((pApp == NULL) || pApp->bDisplaySleeping)
    {
        return 0U;
    }
    return pApp->settings.backlightPct;
}

vmxDeckClientAppActions_t
vmxDeckClientAppHandleInput
(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    const vmxDeckInputEvent_t *pEvent,
    uint32_t                   nowMs
)
{
    vmxDeckClientAppActions_t actions;
    memset(&actions, 0, sizeof(actions));

    if ((pApp == NULL) || (pEvent == NULL) ||
        (pEvent->kind == VMXDECK_INPUT_NONE))
    {
        actions.effectiveBacklightPct =
            vmxDeckClientAppEffectiveBacklight(pApp);
        return actions;
    }

    /* Any input wakes the display from sleep without altering volume/mute. */
    if (pApp->bDisplaySleeping)
    {
        pApp->bDisplaySleeping        = false;
        actions.bUiDirty              = true;
        actions.bFullRedraw           = true;
        actions.bBacklightChanged     = true;
        actions.effectiveBacklightPct = pApp->settings.backlightPct;
        return actions;
    }

    if (pEvent->kind == VMXDECK_INPUT_MODE_LONG_PRESS)
    {
        pApp->bDisplaySleeping        = true;
        actions.bUiDirty              = true;
        actions.bFullRedraw           = true;
        actions.bBacklightChanged     = true;
        actions.effectiveBacklightPct = 0U;
        return actions;
    }

    if (pEvent->kind == VMXDECK_INPUT_MODE_PRESS)
    {
        pApp->mode       = (vmxDeckAppMode_t)(((uint8_t)pApp->mode + 1U) %
                                              (uint8_t)VMXDECK_APP_MODE_COUNT);
        actions.bUiDirty = true;
        actions.bFullRedraw           = true;
        actions.effectiveBacklightPct = pApp->settings.backlightPct;
        if ((pProto != NULL) && (pProto->pState != NULL))
        {
            vmxDeckClientAppSyncScroll(pApp, pProto->pState);
        }
        return actions;
    }

    /* Mode-specific handling for NAV_DELTA, VOL_DELTA, and MUTE_PRESS. */
    switch (pApp->mode)
    {
        case VMXDECK_APP_MODE_MIXER_LIST:
        case VMXDECK_APP_MODE_FOCUS_VU:
        case VMXDECK_APP_MODE_FADER_BANK:
            s_handleMixerModeInput(pApp, pProto, pEvent, nowMs, &actions);
            break;

        case VMXDECK_APP_MODE_SETTINGS:
            s_handleSettingsModeInput(pApp, pProto, pEvent, &actions);
            break;

        case VMXDECK_APP_MODE_DIAGNOSTICS:
            s_handleDiagModeInput(pApp, pProto, pEvent, nowMs, &actions);
            break;

        default: break;
    }

    actions.effectiveBacklightPct = vmxDeckClientAppEffectiveBacklight(pApp);
    return actions;
}

void
vmxDeckClientAppSyncScroll
(
    vmxDeckClientApp_t         *pApp,
    const vmxDeckClientState_t *pState
)
{
    if ((pApp == NULL) || (pState == NULL))
    {
        return;
    }

    if ((pState->itemCount == 0U) || !pState->bHasSelection)
    {
        pApp->listScrollTop   = 0U;
        pApp->faderScrollLeft = 0U;
        return;
    }

    uint8_t sel = pState->selectedIndex;

    /* Keep selection visible inside Mixer List window. */
    if (sel < pApp->listScrollTop)
    {
        pApp->listScrollTop = sel;
    }
    else if (sel >= (uint8_t)(pApp->listScrollTop + pApp->listVisibleRows))
    {
        pApp->listScrollTop = (uint8_t)(sel - pApp->listVisibleRows + 1U);
    }

    /* Keep selection visible inside Fader Bank window. */
    if (sel < pApp->faderScrollLeft)
    {
        pApp->faderScrollLeft = sel;
    }
    else if (sel >= (uint8_t)(pApp->faderScrollLeft + pApp->faderVisibleCols))
    {
        pApp->faderScrollLeft = (uint8_t)(sel - pApp->faderVisibleCols + 1U);
    }
}

const char *
vmxDeckAppModeName
(
    vmxDeckAppMode_t mode
)
{
    switch (mode)
    {
        case VMXDECK_APP_MODE_MIXER_LIST: return "MIXER";
        case VMXDECK_APP_MODE_FOCUS_VU: return "FOCUS VU";
        case VMXDECK_APP_MODE_FADER_BANK: return "FADERS";
        case VMXDECK_APP_MODE_SETTINGS: return "SETTINGS";
        case VMXDECK_APP_MODE_DIAGNOSTICS: return "DIAG";
        default: return "UNKNOWN";
    }
}

/* ==== Static Function Implementations ===================================== */

static uint8_t
s_clampU8Add
(
    uint8_t val,
    int32_t delta,
    uint8_t lo,
    uint8_t hi
)
{
    int32_t next = (int32_t)val + delta;
    if (next < (int32_t)lo)
    {
        return lo;
    }
    if (next > (int32_t)hi)
    {
        return hi;
    }
    return (uint8_t)next;
}

static void
s_adjustSelectedVolume
(
    const vmxDeckClientApp_t  *pApp,
    vmxDeckClientProto_t      *pProto,
    int32_t                    detentDelta,
    uint32_t                   nowMs,
    vmxDeckClientAppActions_t *pActions
)
{
    if ((pProto == NULL) || (pProto->pState == NULL) || (detentDelta == 0))
    {
        return;
    }

    vmxDeckClientItemRef_t ref;
    if (!vmxDeckClientStateGetSelected(pProto->pState, &ref))
    {
        return;
    }

    int32_t step = (int32_t)vmxDeckClientAppVolStepPct(pApp) * detentDelta;

    if (ref.bIsDevice)
    {
        const vmxDeckClientDevice_t *pDev = &pProto->pState->devices[ref.slot];
        uint8_t        curPct             = vmxDeckUq115ToPercent(pDev->volume);
        uint8_t        nextPct = s_clampU8Add(curPct, step, 0U, 100U);
        vmxDeckUq115_t nextVal = vmxDeckUq115FromPercent(nextPct);
        if (nextVal != pDev->volume)
        {
            vmxDeckClientProtoRequestVolume(
                pProto, true, pDev->handle, nextVal, nowMs
            );
            pActions->bUiDirty = true;
        }
    }
    else
    {
        const vmxDeckClientSession_t *pSess =
            &pProto->pState->sessions[ref.slot];
        if (pSess->controlCapability == (uint8_t)VMXDECK_CONTROL_UNSUPPORTED)
        {
            return;
        }
        uint8_t        curPct  = vmxDeckUq115ToPercent(pSess->volume);
        uint8_t        nextPct = s_clampU8Add(curPct, step, 0U, 100U);
        vmxDeckUq115_t nextVal = vmxDeckUq115FromPercent(nextPct);
        if (nextVal != pSess->volume)
        {
            vmxDeckClientProtoRequestVolume(
                pProto, false, pSess->handle, nextVal, nowMs
            );
            pActions->bUiDirty = true;
        }
    }
}

static void
s_toggleSelectedMute
(
    vmxDeckClientProto_t      *pProto,
    vmxDeckClientAppActions_t *pActions
)
{
    if ((pProto == NULL) || (pProto->pState == NULL))
    {
        return;
    }

    vmxDeckClientItemRef_t ref;
    if (!vmxDeckClientStateGetSelected(pProto->pState, &ref))
    {
        return;
    }

    if (ref.bIsDevice)
    {
        const vmxDeckClientDevice_t *pDev = &pProto->pState->devices[ref.slot];
        bool                         bNextMute = (pDev->bIsMuted == 0U);
        (void)vmxDeckClientProtoSendMute(pProto, true, pDev->handle, bNextMute);
        pActions->bUiDirty = true;
    }
    else
    {
        const vmxDeckClientSession_t *pSess =
            &pProto->pState->sessions[ref.slot];
        if (pSess->controlCapability == (uint8_t)VMXDECK_CONTROL_UNSUPPORTED)
        {
            return;
        }
        bool bNextMute = (pSess->bIsMuted == 0U);
        (void)vmxDeckClientProtoSendMute(
            pProto, false, pSess->handle, bNextMute
        );
        pActions->bUiDirty = true;
    }
}

static void
s_handleSettingsVolDelta
(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    int32_t                    delta,
    vmxDeckClientAppActions_t *pActions
)
{
    if (delta == 0)
    {
        return;
    }

    int32_t dir = (delta > 0) ? 1 : -1;

    switch ((vmxDeckSettingItem_t)pApp->settingsCursor)
    {
        case VMXDECK_SETTING_PEAK_RATE:
        {
            uint8_t maxIdx = (uint8_t)((sizeof(peakPeriodOptions) /
                                        sizeof(peakPeriodOptions[0])) -
                                       1U);
            uint8_t next =
                s_clampU8Add(pApp->settings.peakPeriodIdx, dir, 0U, maxIdx);
            if (next != pApp->settings.peakPeriodIdx)
            {
                pApp->settings.peakPeriodIdx = next;
                if (pProto != NULL)
                {
                    (void)vmxDeckClientProtoSendPeakPeriod(
                        pProto, peakPeriodOptions[next]
                    );
                }
                pActions->bUiDirty = true;
            }
            break;
        }

        case VMXDECK_SETTING_VOL_STEP:
        {
            uint8_t maxIdx =
                (uint8_t)((sizeof(volStepOptions) / sizeof(volStepOptions[0])) -
                          1U);
            uint8_t next =
                s_clampU8Add(pApp->settings.volStepIdx, dir, 0U, maxIdx);
            if (next != pApp->settings.volStepIdx)
            {
                pApp->settings.volStepIdx = next;
                pActions->bUiDirty        = true;
            }
            break;
        }

        case VMXDECK_SETTING_BACKLIGHT:
        {
            uint8_t next = s_clampU8Add(
                pApp->settings.backlightPct, delta * 10, 10U, 100U
            );
            if (next != pApp->settings.backlightPct)
            {
                pApp->settings.backlightPct = next;
                pActions->bBacklightChanged = true;
                pActions->bUiDirty          = true;
            }
            break;
        }

        case VMXDECK_SETTING_RESYNC:
        default: break;
    }
}

static void
s_handleMixerModeInput
(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    const vmxDeckInputEvent_t *pEvent,
    uint32_t                   nowMs,
    vmxDeckClientAppActions_t *pActions
)
{
    if (pEvent->kind == VMXDECK_INPUT_NAV_DELTA)
    {
        if ((pProto != NULL) && (pProto->pState != NULL) &&
            vmxDeckClientStateMoveSelection(pProto->pState, pEvent->delta))
        {
            vmxDeckClientAppSyncScroll(pApp, pProto->pState);
            pActions->bUiDirty = true;
        }
    }
    else if (pEvent->kind == VMXDECK_INPUT_VOL_DELTA)
    {
        s_adjustSelectedVolume(pApp, pProto, pEvent->delta, nowMs, pActions);
    }
    else if (pEvent->kind == VMXDECK_INPUT_MUTE_PRESS)
    {
        s_toggleSelectedMute(pProto, pActions);
    }
}

static void
s_handleSettingsModeInput
(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    const vmxDeckInputEvent_t *pEvent,
    vmxDeckClientAppActions_t *pActions
)
{
    if (pEvent->kind == VMXDECK_INPUT_NAV_DELTA)
    {
        uint8_t next = s_clampU8Add(
            pApp->settingsCursor, pEvent->delta, 0U,
            (uint8_t)(VMXDECK_SETTING_COUNT - 1U)
        );
        if (next != pApp->settingsCursor)
        {
            pApp->settingsCursor = next;
            pActions->bUiDirty   = true;
        }
    }
    else if (pEvent->kind == VMXDECK_INPUT_VOL_DELTA)
    {
        s_handleSettingsVolDelta(pApp, pProto, pEvent->delta, pActions);
    }
    else if ((pEvent->kind == VMXDECK_INPUT_MUTE_PRESS) &&
             (pApp->settingsCursor == (uint8_t)VMXDECK_SETTING_RESYNC) &&
             (pProto != NULL))
    {
        (void)vmxDeckClientProtoSendSnapshotRequest(pProto);
        pActions->bUiDirty = true;
    }
}

static void
s_handleDiagModeInput
(
    vmxDeckClientApp_t        *pApp,
    vmxDeckClientProto_t      *pProto,
    const vmxDeckInputEvent_t *pEvent,
    uint32_t                   nowMs,
    vmxDeckClientAppActions_t *pActions
)
{
    if (pEvent->kind == VMXDECK_INPUT_NAV_DELTA)
    {
        uint8_t next = s_clampU8Add(pApp->diagScroll, pEvent->delta, 0U, 1U);
        if (next != pApp->diagScroll)
        {
            pApp->diagScroll   = next;
            pActions->bUiDirty = true;
        }
    }
    else if ((pEvent->kind == VMXDECK_INPUT_MUTE_PRESS) && (pProto != NULL))
    {
        (void)vmxDeckClientProtoSendPing(pProto, nowMs);
        pActions->bUiDirty = true;
    }
}
