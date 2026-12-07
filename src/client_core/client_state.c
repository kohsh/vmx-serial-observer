/**
 * @file client_state.c
 * @brief Implementation of the fixed-capacity C11 audio state mirror.
 */

/* ==== Application Includes ================================================ */

#include <vso/client_core/client_state.h>

/* ==== Library Includes ==================================================== */

#include <vso/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Forward Declarations ================================================ */

static void s_updatePeakSample(vsoUq115_t *pPeak, vsoUq115_t *pPeakHold,
                               uint16_t *pHoldAgeMs, vsoUq115_t newPeak);
static bool s_decayPeakHold(const vsoUq115_t *pPeak, vsoUq115_t *pPeakHold,
                            uint16_t *pHoldAgeMs, uint32_t dtMs);
static void s_reconcileSelection(vsoClientState_t *pState);
static void s_rebuildItemList(vsoClientState_t *pState);
static void s_insertOrUpdateDevice(vsoClientState_t       *pState,
                                   const vsoDeviceAdded_t *pMsg);
static void s_removeDevice(vsoClientState_t *pState, uint16_t handle);
static void s_insertOrUpdateSession(vsoClientState_t        *pState,
                                    const vsoSessionAdded_t *pMsg);
static void s_removeSession(vsoClientState_t *pState, uint16_t handle);
static bool s_applyDeviceUpdated(vsoClientState_t         *pState,
                                 const vsoDeviceUpdated_t *pUpdate);
static bool s_applySessionUpdated(vsoClientState_t          *pState,
                                  const vsoSessionUpdated_t *pUpdate);
static bool s_applyPeakBatch(vsoClientState_t     *pState,
                             const vsoPeakBatch_t *pBatch);

/* ==== Public Function Implementations ===================================== */

void vsoClientStateInit(vsoClientState_t *pState)
{
    if (pState == NULL)
    {
        return;
    }
    memset(pState, 0, sizeof(*pState));
}

void vsoClientStateClear(vsoClientState_t *pState)
{
    if (pState == NULL)
    {
        return;
    }
    uint32_t rev   = pState->revision + 1U;
    uint32_t snaps = pState->completedSnapshots;
    memset(pState, 0, sizeof(*pState));
    pState->revision           = rev;
    pState->completedSnapshots = snaps;
}

bool vsoClientStateApplyMessage(vsoClientState_t   *pState,
                                const vsoMessage_t *pMsg)
{
    if ((pState == NULL) || (pMsg == NULL))
    {
        return false;
    }

    switch ((vsoMsgType_t)pMsg->header.msgType)
    {
        case VSO_MSG_SNAPSHOT_BEGIN:
            pState->deviceCount         = 0U;
            pState->sessionCount        = 0U;
            pState->itemCount           = 0U;
            pState->bSnapshotInProgress = true;
            pState->activeSnapshotId    = pMsg->body.snapshotBegin.snapshotId;
            pState->revision++;
            return true;

        case VSO_MSG_SNAPSHOT_END:
            if (pState->bSnapshotInProgress &&
                (pMsg->body.snapshotEnd.snapshotId == pState->activeSnapshotId))
            {
                pState->bSnapshotInProgress = false;
                pState->completedSnapshots++;
                s_rebuildItemList(pState);
                pState->revision++;
                return true;
            }
            return false;

        case VSO_MSG_DEVICE_ADDED:
            s_insertOrUpdateDevice(pState, &pMsg->body.deviceAdded);
            if (!pState->bSnapshotInProgress)
            {
                s_rebuildItemList(pState);
            }
            pState->revision++;
            return true;

        case VSO_MSG_DEVICE_REMOVED:
            s_removeDevice(pState, pMsg->body.deviceRemoved.deviceHandle);
            s_rebuildItemList(pState);
            pState->revision++;
            return true;

        case VSO_MSG_DEVICE_UPDATED:
            return s_applyDeviceUpdated(pState, &pMsg->body.deviceUpdated);

        case VSO_MSG_SESSION_ADDED:
            s_insertOrUpdateSession(pState, &pMsg->body.sessionAdded);
            if (!pState->bSnapshotInProgress)
            {
                s_rebuildItemList(pState);
            }
            pState->revision++;
            return true;

        case VSO_MSG_SESSION_REMOVED:
            s_removeSession(pState, pMsg->body.sessionRemoved.sessionHandle);
            s_rebuildItemList(pState);
            pState->revision++;
            return true;

        case VSO_MSG_SESSION_UPDATED:
            return s_applySessionUpdated(pState, &pMsg->body.sessionUpdated);

        case VSO_MSG_PEAK_BATCH:
            return s_applyPeakBatch(pState, &pMsg->body.peakBatch);

        default: return false;
    }
}

bool vsoClientStateTickPeaks(vsoClientState_t *pState, uint32_t dtMs)
{
    if ((pState == NULL) || (dtMs == 0U))
    {
        return false;
    }

    bool bChanged = false;
    for (uint8_t d = 0U; d < pState->deviceCount; ++d)
    {
        vsoClientDevice_t *pDev = &pState->devices[d];
        if (s_decayPeakHold(&pDev->peak, &pDev->peakHold, &pDev->peakHoldAgeMs,
                            dtMs))
        {
            bChanged = true;
        }
    }
    for (uint8_t s = 0U; s < pState->sessionCount; ++s)
    {
        vsoClientSession_t *pSess = &pState->sessions[s];
        if (s_decayPeakHold(&pSess->peak, &pSess->peakHold,
                            &pSess->peakHoldAgeMs, dtMs))
        {
            bChanged = true;
        }
    }
    return bChanged;
}

bool vsoClientStateMoveSelection(vsoClientState_t *pState, int32_t delta)
{
    if ((pState == NULL) || (pState->itemCount == 0U) || (delta == 0))
    {
        return false;
    }

    int32_t next = (int32_t)pState->selectedIndex + delta;
    if (next < 0)
    {
        next = 0;
    }
    else if (next >= (int32_t)pState->itemCount)
    {
        next = (int32_t)pState->itemCount - 1;
    }

    uint8_t nextIdx = (uint8_t)next;
    if (pState->bHasSelection && (nextIdx == pState->selectedIndex))
    {
        return false;
    }

    pState->bHasSelection     = true;
    pState->selectedIndex     = nextIdx;
    pState->bSelectedIsDevice = pState->items[nextIdx].bIsDevice;
    pState->selectedHandle    = pState->items[nextIdx].handle;
    return true;
}

bool vsoClientStateGetSelected(const vsoClientState_t *pState,
                               vsoClientItemRef_t     *pOutRef)
{
    if ((pState == NULL) || (pOutRef == NULL) || !pState->bHasSelection ||
        (pState->selectedIndex >= pState->itemCount))
    {
        return false;
    }
    *pOutRef = pState->items[pState->selectedIndex];
    return true;
}

vsoClientDevice_t *vsoClientStateFindDevice(vsoClientState_t *pState,
                                            uint16_t          handle)
{
    if ((pState == NULL) || (handle == VSO_INVALID_HANDLE))
    {
        return NULL;
    }
    for (uint8_t i = 0U; i < pState->deviceCount; ++i)
    {
        if (pState->devices[i].handle == handle)
        {
            return &pState->devices[i];
        }
    }
    return NULL;
}

const vsoClientDevice_t *
vsoClientStateFindDeviceConst(const vsoClientState_t *pState, uint16_t handle)
{
    if ((pState == NULL) || (handle == VSO_INVALID_HANDLE))
    {
        return NULL;
    }
    for (uint8_t i = 0U; i < pState->deviceCount; ++i)
    {
        if (pState->devices[i].handle == handle)
        {
            return &pState->devices[i];
        }
    }
    return NULL;
}

vsoClientSession_t *vsoClientStateFindSession(vsoClientState_t *pState,
                                              uint16_t          handle)
{
    if ((pState == NULL) || (handle == VSO_INVALID_HANDLE))
    {
        return NULL;
    }
    for (uint8_t i = 0U; i < pState->sessionCount; ++i)
    {
        if (pState->sessions[i].handle == handle)
        {
            return &pState->sessions[i];
        }
    }
    return NULL;
}

const vsoClientSession_t *
vsoClientStateFindSessionConst(const vsoClientState_t *pState, uint16_t handle)
{
    if ((pState == NULL) || (handle == VSO_INVALID_HANDLE))
    {
        return NULL;
    }
    for (uint8_t i = 0U; i < pState->sessionCount; ++i)
    {
        if (pState->sessions[i].handle == handle)
        {
            return &pState->sessions[i];
        }
    }
    return NULL;
}

uint8_t vsoUq115ToPercent(vsoUq115_t value)
{
    uint32_t clamped = (uint32_t)vsoUq115Clamp(value);
    uint32_t pct =
        ((clamped * 100U) + ((uint32_t)VSO_UQ1_15_ONE / 2U)) / VSO_UQ1_15_ONE;
    return (pct > 100U) ? 100U : (uint8_t)pct;
}

vsoUq115_t vsoUq115FromPercent(uint8_t percent)
{
    if (percent == 0U)
    {
        return VSO_UQ1_15_ZERO;
    }
    if (percent >= 100U)
    {
        return VSO_UQ1_15_ONE;
    }
    return (vsoUq115_t)((((uint32_t)percent * VSO_UQ1_15_ONE) + 50U) / 100U);
}

/* ==== Static Function Implementations ===================================== */

static void s_updatePeakSample(vsoUq115_t *pPeak, vsoUq115_t *pPeakHold,
                               uint16_t *pHoldAgeMs, vsoUq115_t newPeak)
{
    vsoUq115_t clamped = vsoUq115Clamp(newPeak);
    *pPeak             = clamped;
    if (clamped >= *pPeakHold)
    {
        *pPeakHold  = clamped;
        *pHoldAgeMs = 0U;
    }
}

static bool s_decayPeakHold(const vsoUq115_t *pPeak, vsoUq115_t *pPeakHold,
                            uint16_t *pHoldAgeMs, uint32_t dtMs)
{
    if (*pPeakHold <= *pPeak)
    {
        if (*pPeakHold < *pPeak)
        {
            *pPeakHold  = *pPeak;
            *pHoldAgeMs = 0U;
            return true;
        }
        return false;
    }

    uint32_t age = (uint32_t)(*pHoldAgeMs) + dtMs;
    if (age < VSO_CLIENT_PEAK_HOLD_MS)
    {
        *pHoldAgeMs = (uint16_t)age;
        return false;
    }

    *pHoldAgeMs = VSO_CLIENT_PEAK_HOLD_MS;

    /* Smooth decay: ~0.75 full-scale per second (24 UQ1.15 units per ms). */
    uint32_t drop = dtMs * 24U;
    if (drop == 0U)
    {
        drop = 1U;
    }

    vsoUq115_t next =
        (*pPeakHold > drop) ? (vsoUq115_t)((uint32_t)*pPeakHold - drop) : 0U;
    if (next < *pPeak)
    {
        next = *pPeak;
    }

    if (next != *pPeakHold)
    {
        *pPeakHold = next;
        return true;
    }
    return false;
}

static void s_reconcileSelection(vsoClientState_t *pState)
{
    if (pState->itemCount == 0U)
    {
        pState->bHasSelection     = false;
        pState->selectedIndex     = 0U;
        pState->selectedHandle    = VSO_INVALID_HANDLE;
        pState->bSelectedIsDevice = true;
        return;
    }

    if (pState->bHasSelection)
    {
        for (uint8_t i = 0U; i < pState->itemCount; ++i)
        {
            if ((pState->items[i].bIsDevice == pState->bSelectedIsDevice) &&
                (pState->items[i].handle == pState->selectedHandle))
            {
                pState->selectedIndex = i;
                return;
            }
        }
    }

    /* Fall back to clamped previous index (or index 0). */
    uint8_t idx = pState->selectedIndex;
    if (idx >= pState->itemCount)
    {
        idx = (uint8_t)(pState->itemCount - 1U);
    }
    pState->bHasSelection     = true;
    pState->selectedIndex     = idx;
    pState->bSelectedIsDevice = pState->items[idx].bIsDevice;
    pState->selectedHandle    = pState->items[idx].handle;
}

/*
 * Rebuilds the deterministic flattened list: default device first (+ its
 * sessions), then remaining devices in handle order (+ their sessions), then
 * orphan sessions.
 */
static void s_rebuildItemList(vsoClientState_t *pState)
{
    pState->itemCount = 0U;

    bool bDevAdded[VSO_CLIENT_MAX_DEVICES];
    bool bSessAdded[VSO_CLIENT_MAX_SESSIONS];
    memset(bDevAdded, 0, sizeof(bDevAdded));
    memset(bSessAdded, 0, sizeof(bSessAdded));

    /* Pass 0: default devices first; Pass 1: all remaining devices. */
    for (int pass = 0; pass < 2; ++pass)
    {
        for (uint8_t d = 0U; d < pState->deviceCount; ++d)
        {
            if (bDevAdded[d])
            {
                continue;
            }
            bool bIsDef = (pState->devices[d].bIsDefault != 0U);
            if (((pass == 0) && !bIsDef) || ((pass == 1) && bIsDef))
            {
                continue;
            }

            if (pState->itemCount < VSO_CLIENT_MAX_ITEMS)
            {
                vsoClientItemRef_t *pRef = &pState->items[pState->itemCount++];
                pRef->bIsDevice          = true;
                pRef->slot               = d;
                pRef->handle             = pState->devices[d].handle;
            }
            bDevAdded[d] = true;

            /* Append child sessions belonging to this device. */
            uint16_t devH = pState->devices[d].handle;
            for (uint8_t s = 0U; s < pState->sessionCount; ++s)
            {
                if (!bSessAdded[s] &&
                    (pState->sessions[s].deviceHandle == devH))
                {
                    if (pState->itemCount < VSO_CLIENT_MAX_ITEMS)
                    {
                        vsoClientItemRef_t *pSref =
                            &pState->items[pState->itemCount++];
                        pSref->bIsDevice = false;
                        pSref->slot      = s;
                        pSref->handle    = pState->sessions[s].handle;
                    }
                    bSessAdded[s] = true;
                }
            }
        }
    }

    /* Append any orphan sessions whose parent device is not present. */
    for (uint8_t s = 0U; s < pState->sessionCount; ++s)
    {
        if (!bSessAdded[s] && (pState->itemCount < VSO_CLIENT_MAX_ITEMS))
        {
            vsoClientItemRef_t *pSref = &pState->items[pState->itemCount++];
            pSref->bIsDevice          = false;
            pSref->slot               = s;
            pSref->handle             = pState->sessions[s].handle;
            bSessAdded[s]             = true;
        }
    }

    s_reconcileSelection(pState);
}

static void s_insertOrUpdateDevice(vsoClientState_t       *pState,
                                   const vsoDeviceAdded_t *pMsg)
{
    vsoClientDevice_t *pDev =
        vsoClientStateFindDevice(pState, pMsg->deviceHandle);
    if (pDev == NULL)
    {
        if (pState->deviceCount >= VSO_CLIENT_MAX_DEVICES)
        {
            return;
        }
        pDev = &pState->devices[pState->deviceCount++];
        memset(pDev, 0, sizeof(*pDev));
    }

    pDev->handle     = pMsg->deviceHandle;
    pDev->state      = pMsg->state;
    pDev->bIsDefault = pMsg->bIsDefault;
    pDev->volume     = vsoUq115Clamp(pMsg->volume);
    pDev->bIsMuted   = pMsg->bIsMuted;
    vsoCopyName(pDev->name, &pDev->nameLen, pMsg->name, pMsg->nameLen);
}

static void s_removeDevice(vsoClientState_t *pState, uint16_t handle)
{
    for (uint8_t i = 0U; i < pState->deviceCount; ++i)
    {
        if (pState->devices[i].handle == handle)
        {
            for (uint8_t j = i; (uint8_t)(j + 1U) < pState->deviceCount; ++j)
            {
                pState->devices[j] = pState->devices[j + 1U];
            }
            pState->deviceCount--;
            break;
        }
    }

    /*
     * Also drop sessions tied to the removed device so stale rows don't linger.
     */
    uint8_t dst = 0U;
    for (uint8_t i = 0U; i < pState->sessionCount; ++i)
    {
        if (pState->sessions[i].deviceHandle != handle)
        {
            if (dst != i)
            {
                pState->sessions[dst] = pState->sessions[i];
            }
            dst++;
        }
    }
    pState->sessionCount = dst;
}

static void s_insertOrUpdateSession(vsoClientState_t        *pState,
                                    const vsoSessionAdded_t *pMsg)
{
    vsoClientSession_t *pSess =
        vsoClientStateFindSession(pState, pMsg->sessionHandle);
    if (pSess == NULL)
    {
        if (pState->sessionCount >= VSO_CLIENT_MAX_SESSIONS)
        {
            return;
        }
        pSess = &pState->sessions[pState->sessionCount++];
        memset(pSess, 0, sizeof(*pSess));
    }

    pSess->handle            = pMsg->sessionHandle;
    pSess->deviceHandle      = pMsg->deviceHandle;
    pSess->processId         = pMsg->processId;
    pSess->state             = pMsg->state;
    pSess->controlCapability = pMsg->controlCapability;
    pSess->bIsSystemSounds   = pMsg->bIsSystemSounds;
    pSess->volume            = vsoUq115Clamp(pMsg->volume);
    pSess->bIsMuted          = pMsg->bIsMuted;
    vsoCopyName(pSess->name, &pSess->nameLen, pMsg->name, pMsg->nameLen);
}

static void s_removeSession(vsoClientState_t *pState, uint16_t handle)
{
    for (uint8_t i = 0U; i < pState->sessionCount; ++i)
    {
        if (pState->sessions[i].handle == handle)
        {
            for (uint8_t j = i; (uint8_t)(j + 1U) < pState->sessionCount; ++j)
            {
                pState->sessions[j] = pState->sessions[j + 1U];
            }
            pState->sessionCount--;
            break;
        }
    }
}

static bool s_applyDeviceUpdated(vsoClientState_t         *pState,
                                 const vsoDeviceUpdated_t *pUpdate)
{
    vsoClientDevice_t *pDev =
        vsoClientStateFindDevice(pState, pUpdate->deviceHandle);
    if (pDev == NULL)
    {
        return false;
    }

    bool bReorder = false;
    if ((pUpdate->fieldMask & VSO_DEV_FIELD_NAME) != 0U)
    {
        vsoCopyName(pDev->name, &pDev->nameLen, pUpdate->name,
                    pUpdate->nameLen);
    }
    if ((pUpdate->fieldMask & VSO_DEV_FIELD_STATE) != 0U)
    {
        pDev->state = pUpdate->state;
    }
    if (((pUpdate->fieldMask & VSO_DEV_FIELD_DEFAULT) != 0U) &&
        (pDev->bIsDefault != pUpdate->bIsDefault))
    {
        pDev->bIsDefault = pUpdate->bIsDefault;
        bReorder         = true;
    }
    if ((pUpdate->fieldMask & VSO_DEV_FIELD_VOLUME) != 0U)
    {
        pDev->volume = vsoUq115Clamp(pUpdate->volume);
    }
    if ((pUpdate->fieldMask & VSO_DEV_FIELD_MUTE) != 0U)
    {
        pDev->bIsMuted = pUpdate->bIsMuted;
    }
    if (bReorder)
    {
        s_rebuildItemList(pState);
    }
    pState->revision++;
    return true;
}

static bool s_applySessionUpdated(vsoClientState_t          *pState,
                                  const vsoSessionUpdated_t *pUpdate)
{
    vsoClientSession_t *pSess =
        vsoClientStateFindSession(pState, pUpdate->sessionHandle);
    if (pSess == NULL)
    {
        return false;
    }

    if ((pUpdate->fieldMask & VSO_SESS_FIELD_NAME) != 0U)
    {
        vsoCopyName(pSess->name, &pSess->nameLen, pUpdate->name,
                    pUpdate->nameLen);
    }
    if ((pUpdate->fieldMask & VSO_SESS_FIELD_STATE) != 0U)
    {
        pSess->state = pUpdate->state;
    }
    if ((pUpdate->fieldMask & VSO_SESS_FIELD_CONTROL_CAPABILITY) != 0U)
    {
        pSess->controlCapability = pUpdate->controlCapability;
    }
    if ((pUpdate->fieldMask & VSO_SESS_FIELD_VOLUME) != 0U)
    {
        pSess->volume = vsoUq115Clamp(pUpdate->volume);
    }
    if ((pUpdate->fieldMask & VSO_SESS_FIELD_MUTE) != 0U)
    {
        pSess->bIsMuted = pUpdate->bIsMuted;
    }
    pState->revision++;
    return true;
}

static bool s_applyPeakBatch(vsoClientState_t     *pState,
                             const vsoPeakBatch_t *pBatch)
{
    bool bChanged = false;
    for (uint8_t i = 0U; i < pBatch->count; ++i)
    {
        const vsoPeakEntry_t *pEntry = &pBatch->entries[i];
        if (pEntry->kind == (uint8_t)VSO_PEAK_TARGET_DEVICE)
        {
            vsoClientDevice_t *pDev =
                vsoClientStateFindDevice(pState, pEntry->handle);
            if (pDev != NULL)
            {
                s_updatePeakSample(&pDev->peak, &pDev->peakHold,
                                   &pDev->peakHoldAgeMs, pEntry->peak);
                bChanged = true;
            }
        }
        else if (pEntry->kind == (uint8_t)VSO_PEAK_TARGET_SESSION)
        {
            vsoClientSession_t *pSess =
                vsoClientStateFindSession(pState, pEntry->handle);
            if (pSess != NULL)
            {
                s_updatePeakSample(&pSess->peak, &pSess->peakHold,
                                   &pSess->peakHoldAgeMs, pEntry->peak);
                bChanged = true;
            }
        }
    }
    return bChanged;
}
