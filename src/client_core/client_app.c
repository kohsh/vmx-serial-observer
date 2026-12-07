/**
 * @file client_app.c
 * @brief Implementation of the embedded client application mode and input
 *        controller.
 */

/* ==== Application Includes ================================================ */

#include <vso/client_core/client_app.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Defines ============================================================= */

#define MIXER_LIST_VISIBLE_ROWS (5U)
#define FADER_BANK_VISIBLE_COLS (4U)

/* ==== Internal Constants ================================================== */

static const uint16_t peakPeriodOptions[] = {20U, 50U, 100U, 0U};
static const uint8_t  volStepOptions[]    = {1U, 2U, 5U};

/* ==== Forward Declarations ================================================ */

static uint8_t s_clampU8Add(uint8_t val, int32_t delta, uint8_t lo, uint8_t hi);
static void    s_adjustSelectedVolume(const vsoClientApp_t *pApp,
                                      vsoClientProto_t     *pProto,
                                      int32_t detentDelta, uint32_t nowMs,
                                      vsoClientAppActions_t *pActions);
static void    s_toggleSelectedMute(vsoClientProto_t      *pProto,
                                    vsoClientAppActions_t *pActions);
static void    s_handleSettingsVolDelta(vsoClientApp_t   *pApp,
                                        vsoClientProto_t *pProto, int32_t delta,
                                        vsoClientAppActions_t *pActions);
static void    s_handleMixerModeInput(vsoClientApp_t        *pApp,
                                      vsoClientProto_t      *pProto,
                                      const vsoInputEvent_t *pEvent,
                                      uint32_t               nowMs,
                                      vsoClientAppActions_t *pActions);
static void    s_handleSettingsModeInput(vsoClientApp_t        *pApp,
                                         vsoClientProto_t      *pProto,
                                         const vsoInputEvent_t *pEvent,
                                         vsoClientAppActions_t *pActions);
static void s_handleDiagModeInput(vsoClientApp_t        *pApp,
                                  vsoClientProto_t      *pProto,
                                  const vsoInputEvent_t *pEvent, uint32_t nowMs,
                                  vsoClientAppActions_t *pActions);

/* ==== Public Function Implementations ===================================== */

void vsoClientAppInit(vsoClientApp_t *pApp)
{
    if (pApp == NULL)
    {
        return;
    }
    memset(pApp, 0, sizeof(*pApp));
    pApp->mode                   = VSO_APP_MODE_MIXER_LIST;
    pApp->settings.peakPeriodIdx = 1U;   /* 50 ms (20 Hz) */
    pApp->settings.volStepIdx    = 1U;   /* 2% per detent */
    pApp->settings.backlightPct  = 100U; /* Full brightness */
}

uint16_t vsoClientAppPeakPeriodMs(const vsoClientApp_t *pApp)
{
    if (pApp == NULL)
    {
        return VSO_CLIENT_DEFAULT_PEAK_MS;
    }
    uint8_t idx = pApp->settings.peakPeriodIdx;
    if (idx >=
        (uint8_t)(sizeof(peakPeriodOptions) / sizeof(peakPeriodOptions[0])))
    {
        idx = 1U;
    }
    return peakPeriodOptions[idx];
}

uint8_t vsoClientAppVolStepPct(const vsoClientApp_t *pApp)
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

uint8_t vsoClientAppEffectiveBacklight(const vsoClientApp_t *pApp)
{
    if ((pApp == NULL) || pApp->bDisplaySleeping)
    {
        return 0U;
    }
    return pApp->settings.backlightPct;
}

vsoClientAppActions_t vsoClientAppHandleInput(vsoClientApp_t        *pApp,
                                              vsoClientProto_t      *pProto,
                                              const vsoInputEvent_t *pEvent,
                                              uint32_t               nowMs)
{
    vsoClientAppActions_t actions;
    memset(&actions, 0, sizeof(actions));

    if ((pApp == NULL) || (pEvent == NULL) || (pEvent->kind == VSO_INPUT_NONE))
    {
        actions.effectiveBacklightPct = vsoClientAppEffectiveBacklight(pApp);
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

    if (pEvent->kind == VSO_INPUT_MODE_LONG_PRESS)
    {
        pApp->bDisplaySleeping        = true;
        actions.bUiDirty              = true;
        actions.bFullRedraw           = true;
        actions.bBacklightChanged     = true;
        actions.effectiveBacklightPct = 0U;
        return actions;
    }

    if (pEvent->kind == VSO_INPUT_MODE_PRESS)
    {
        pApp->mode          = (vsoAppMode_t)(((uint8_t)pApp->mode + 1U) %
                                             (uint8_t)VSO_APP_MODE_COUNT);
        actions.bUiDirty    = true;
        actions.bFullRedraw = true;
        actions.effectiveBacklightPct = pApp->settings.backlightPct;
        if ((pProto != NULL) && (pProto->pState != NULL))
        {
            vsoClientAppSyncScroll(pApp, pProto->pState);
        }
        return actions;
    }

    /* Mode-specific handling for NAV_DELTA, VOL_DELTA, and MUTE_PRESS. */
    switch (pApp->mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
        case VSO_APP_MODE_FOCUS_VU:
        case VSO_APP_MODE_FADER_BANK:
            s_handleMixerModeInput(pApp, pProto, pEvent, nowMs, &actions);
            break;

        case VSO_APP_MODE_SETTINGS:
            s_handleSettingsModeInput(pApp, pProto, pEvent, &actions);
            break;

        case VSO_APP_MODE_DIAGNOSTICS:
            s_handleDiagModeInput(pApp, pProto, pEvent, nowMs, &actions);
            break;

        default: break;
    }

    actions.effectiveBacklightPct = vsoClientAppEffectiveBacklight(pApp);
    return actions;
}

void vsoClientAppSyncScroll(vsoClientApp_t         *pApp,
                            const vsoClientState_t *pState)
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
    else if (sel >= (uint8_t)(pApp->listScrollTop + MIXER_LIST_VISIBLE_ROWS))
    {
        pApp->listScrollTop = (uint8_t)(sel - MIXER_LIST_VISIBLE_ROWS + 1U);
    }

    /* Keep selection visible inside 4-strip Fader Bank window. */
    if (sel < pApp->faderScrollLeft)
    {
        pApp->faderScrollLeft = sel;
    }
    else if (sel >= (uint8_t)(pApp->faderScrollLeft + FADER_BANK_VISIBLE_COLS))
    {
        pApp->faderScrollLeft = (uint8_t)(sel - FADER_BANK_VISIBLE_COLS + 1U);
    }
}

const char *vsoAppModeName(vsoAppMode_t mode)
{
    switch (mode)
    {
        case VSO_APP_MODE_MIXER_LIST: return "MIXER";
        case VSO_APP_MODE_FOCUS_VU: return "FOCUS VU";
        case VSO_APP_MODE_FADER_BANK: return "FADERS";
        case VSO_APP_MODE_SETTINGS: return "SETTINGS";
        case VSO_APP_MODE_DIAGNOSTICS: return "DIAG";
        default: return "UNKNOWN";
    }
}

/* ==== Static Function Implementations ===================================== */

static uint8_t s_clampU8Add(uint8_t val, int32_t delta, uint8_t lo, uint8_t hi)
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

static void s_adjustSelectedVolume(const vsoClientApp_t *pApp,
                                   vsoClientProto_t     *pProto,
                                   int32_t detentDelta, uint32_t nowMs,
                                   vsoClientAppActions_t *pActions)
{
    if ((pProto == NULL) || (pProto->pState == NULL) || (detentDelta == 0))
    {
        return;
    }

    vsoClientItemRef_t ref;
    if (!vsoClientStateGetSelected(pProto->pState, &ref))
    {
        return;
    }

    int32_t step = (int32_t)vsoClientAppVolStepPct(pApp) * detentDelta;

    if (ref.bIsDevice)
    {
        const vsoClientDevice_t *pDev    = &pProto->pState->devices[ref.slot];
        uint8_t                  curPct  = vsoUq115ToPercent(pDev->volume);
        uint8_t                  nextPct = s_clampU8Add(curPct, step, 0U, 100U);
        vsoUq115_t               nextVal = vsoUq115FromPercent(nextPct);
        if (nextVal != pDev->volume)
        {
            vsoClientProtoRequestVolume(pProto, true, pDev->handle, nextVal,
                                        nowMs);
            pActions->bUiDirty = true;
        }
    }
    else
    {
        const vsoClientSession_t *pSess = &pProto->pState->sessions[ref.slot];
        if (pSess->controlCapability == (uint8_t)VSO_CONTROL_UNSUPPORTED)
        {
            return;
        }
        uint8_t    curPct  = vsoUq115ToPercent(pSess->volume);
        uint8_t    nextPct = s_clampU8Add(curPct, step, 0U, 100U);
        vsoUq115_t nextVal = vsoUq115FromPercent(nextPct);
        if (nextVal != pSess->volume)
        {
            vsoClientProtoRequestVolume(pProto, false, pSess->handle, nextVal,
                                        nowMs);
            pActions->bUiDirty = true;
        }
    }
}

static void s_toggleSelectedMute(vsoClientProto_t      *pProto,
                                 vsoClientAppActions_t *pActions)
{
    if ((pProto == NULL) || (pProto->pState == NULL))
    {
        return;
    }

    vsoClientItemRef_t ref;
    if (!vsoClientStateGetSelected(pProto->pState, &ref))
    {
        return;
    }

    if (ref.bIsDevice)
    {
        const vsoClientDevice_t *pDev      = &pProto->pState->devices[ref.slot];
        bool                     bNextMute = (pDev->bIsMuted == 0U);
        (void)vsoClientProtoSendMute(pProto, true, pDev->handle, bNextMute);
        pActions->bUiDirty = true;
    }
    else
    {
        const vsoClientSession_t *pSess = &pProto->pState->sessions[ref.slot];
        if (pSess->controlCapability == (uint8_t)VSO_CONTROL_UNSUPPORTED)
        {
            return;
        }
        bool bNextMute = (pSess->bIsMuted == 0U);
        (void)vsoClientProtoSendMute(pProto, false, pSess->handle, bNextMute);
        pActions->bUiDirty = true;
    }
}

static void s_handleSettingsVolDelta(vsoClientApp_t   *pApp,
                                     vsoClientProto_t *pProto, int32_t delta,
                                     vsoClientAppActions_t *pActions)
{
    if (delta == 0)
    {
        return;
    }

    int32_t dir = (delta > 0) ? 1 : -1;

    switch ((vsoSettingItem_t)pApp->settingsCursor)
    {
        case VSO_SETTING_PEAK_RATE:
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
                    (void)vsoClientProtoSendPeakPeriod(pProto,
                                                       peakPeriodOptions[next]);
                }
                pActions->bUiDirty = true;
            }
            break;
        }

        case VSO_SETTING_VOL_STEP:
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

        case VSO_SETTING_BACKLIGHT:
        {
            uint8_t next = s_clampU8Add(pApp->settings.backlightPct, delta * 10,
                                        10U, 100U);
            if (next != pApp->settings.backlightPct)
            {
                pApp->settings.backlightPct = next;
                pActions->bBacklightChanged = true;
                pActions->bUiDirty          = true;
            }
            break;
        }

        case VSO_SETTING_RESYNC:
        default: break;
    }
}

static void s_handleMixerModeInput(vsoClientApp_t        *pApp,
                                   vsoClientProto_t      *pProto,
                                   const vsoInputEvent_t *pEvent,
                                   uint32_t               nowMs,
                                   vsoClientAppActions_t *pActions)
{
    if (pEvent->kind == VSO_INPUT_NAV_DELTA)
    {
        if ((pProto != NULL) && (pProto->pState != NULL) &&
            vsoClientStateMoveSelection(pProto->pState, pEvent->delta))
        {
            vsoClientAppSyncScroll(pApp, pProto->pState);
            pActions->bUiDirty = true;
        }
    }
    else if (pEvent->kind == VSO_INPUT_VOL_DELTA)
    {
        s_adjustSelectedVolume(pApp, pProto, pEvent->delta, nowMs, pActions);
    }
    else if (pEvent->kind == VSO_INPUT_MUTE_PRESS)
    {
        s_toggleSelectedMute(pProto, pActions);
    }
}

static void s_handleSettingsModeInput(vsoClientApp_t        *pApp,
                                      vsoClientProto_t      *pProto,
                                      const vsoInputEvent_t *pEvent,
                                      vsoClientAppActions_t *pActions)
{
    if (pEvent->kind == VSO_INPUT_NAV_DELTA)
    {
        uint8_t next = s_clampU8Add(pApp->settingsCursor, pEvent->delta, 0U,
                                    (uint8_t)(VSO_SETTING_COUNT - 1U));
        if (next != pApp->settingsCursor)
        {
            pApp->settingsCursor = next;
            pActions->bUiDirty   = true;
        }
    }
    else if (pEvent->kind == VSO_INPUT_VOL_DELTA)
    {
        s_handleSettingsVolDelta(pApp, pProto, pEvent->delta, pActions);
    }
    else if ((pEvent->kind == VSO_INPUT_MUTE_PRESS) &&
             (pApp->settingsCursor == (uint8_t)VSO_SETTING_RESYNC) &&
             (pProto != NULL))
    {
        (void)vsoClientProtoSendSnapshotRequest(pProto);
        pActions->bUiDirty = true;
    }
}

static void s_handleDiagModeInput(vsoClientApp_t        *pApp,
                                  vsoClientProto_t      *pProto,
                                  const vsoInputEvent_t *pEvent, uint32_t nowMs,
                                  vsoClientAppActions_t *pActions)
{
    if (pEvent->kind == VSO_INPUT_NAV_DELTA)
    {
        uint8_t next = s_clampU8Add(pApp->diagScroll, pEvent->delta, 0U, 1U);
        if (next != pApp->diagScroll)
        {
            pApp->diagScroll   = next;
            pActions->bUiDirty = true;
        }
    }
    else if ((pEvent->kind == VSO_INPUT_MUTE_PRESS) && (pProto != NULL))
    {
        (void)vsoClientProtoSendPing(pProto, nowMs);
        pActions->bUiDirty = true;
    }
}
