/**
 * @file client_state.c
 * @brief Implementation of the fixed-capacity C11 audio state mirror.
 */

/* ==== Application Includes ================================================ */

#include <vmxdeck/client_core/client_state.h>

/* ==== Library Includes ==================================================== */

#include <vmxdeck/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Forward Declarations ================================================ */

static void s_updatePeakSample(
    vmxDeckUq115_t *pPeak,
    vmxDeckUq115_t *pPeakHold,
    uint16_t       *pHoldAgeMs,
    vmxDeckUq115_t  newPeak
);
static bool s_decayPeakHold(
    const vmxDeckUq115_t *pPeak,
    vmxDeckUq115_t       *pPeakHold,
    uint16_t             *pHoldAgeMs,
    uint32_t              dtMs
);
static void s_reconcileSelection(vmxDeckClientState_t *pState);
static void s_rebuildItemList(vmxDeckClientState_t *pState);
static void s_insertOrUpdateDevice(
    vmxDeckClientState_t       *pState,
    const vmxDeckDeviceAdded_t *pMsg
);
static void s_removeDevice(vmxDeckClientState_t *pState, uint16_t handle);
static void s_insertOrUpdateSession(
    vmxDeckClientState_t        *pState,
    const vmxDeckSessionAdded_t *pMsg
);
static void s_removeSession(vmxDeckClientState_t *pState, uint16_t handle);
static bool s_applyDeviceUpdated(
    vmxDeckClientState_t         *pState,
    const vmxDeckDeviceUpdated_t *pUpdate
);
static bool s_applySessionUpdated(
    vmxDeckClientState_t          *pState,
    const vmxDeckSessionUpdated_t *pUpdate
);
static bool s_applyPeakBatch(
    vmxDeckClientState_t     *pState,
    const vmxDeckPeakBatch_t *pBatch
);

/* ==== Public Function Implementations ===================================== */

void
vmxDeckClientStateInit
(
    vmxDeckClientState_t *pState
)
{
    if (pState == NULL)
    {
        return;
    }
    memset(pState, 0, sizeof(*pState));
}

void
vmxDeckClientStateClear
(
    vmxDeckClientState_t *pState
)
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

bool
vmxDeckClientStateApplyMessage
(
    vmxDeckClientState_t   *pState,
    const vmxDeckMessage_t *pMsg
)
{
    if ((pState == NULL) || (pMsg == NULL))
    {
        return false;
    }

    switch ((vmxDeckMsgType_t)pMsg->header.msgType)
    {
        case VMXDECK_MSG_SNAPSHOT_BEGIN:
            pState->deviceCount         = 0U;
            pState->sessionCount        = 0U;
            pState->itemCount           = 0U;
            pState->bSnapshotInProgress = true;
            pState->activeSnapshotId    = pMsg->body.snapshotBegin.snapshotId;
            pState->revision++;
            return true;

        case VMXDECK_MSG_SNAPSHOT_END:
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

        case VMXDECK_MSG_DEVICE_ADDED:
            s_insertOrUpdateDevice(pState, &pMsg->body.deviceAdded);
            if (!pState->bSnapshotInProgress)
            {
                s_rebuildItemList(pState);
            }
            pState->revision++;
            return true;

        case VMXDECK_MSG_DEVICE_REMOVED:
            s_removeDevice(pState, pMsg->body.deviceRemoved.deviceHandle);
            s_rebuildItemList(pState);
            pState->revision++;
            return true;

        case VMXDECK_MSG_DEVICE_UPDATED:
            return s_applyDeviceUpdated(pState, &pMsg->body.deviceUpdated);

        case VMXDECK_MSG_SESSION_ADDED:
            s_insertOrUpdateSession(pState, &pMsg->body.sessionAdded);
            if (!pState->bSnapshotInProgress)
            {
                s_rebuildItemList(pState);
            }
            pState->revision++;
            return true;

        case VMXDECK_MSG_SESSION_REMOVED:
            s_removeSession(pState, pMsg->body.sessionRemoved.sessionHandle);
            s_rebuildItemList(pState);
            pState->revision++;
            return true;

        case VMXDECK_MSG_SESSION_UPDATED:
            return s_applySessionUpdated(pState, &pMsg->body.sessionUpdated);

        case VMXDECK_MSG_PEAK_BATCH:
            return s_applyPeakBatch(pState, &pMsg->body.peakBatch);

        default: return false;
    }
}

bool
vmxDeckClientStateTickPeaks
(
    vmxDeckClientState_t *pState,
    uint32_t              dtMs
)
{
    if ((pState == NULL) || (dtMs == 0U))
    {
        return false;
    }

    bool bChanged = false;
    for (uint8_t d = 0U; d < pState->deviceCount; ++d)
    {
        vmxDeckClientDevice_t *pDev = &pState->devices[d];
        if (s_decayPeakHold(
                &pDev->peak, &pDev->peakHold, &pDev->peakHoldAgeMs, dtMs
            ))
        {
            bChanged = true;
        }
    }
    for (uint8_t s = 0U; s < pState->sessionCount; ++s)
    {
        vmxDeckClientSession_t *pSess = &pState->sessions[s];
        if (s_decayPeakHold(
                &pSess->peak, &pSess->peakHold, &pSess->peakHoldAgeMs, dtMs
            ))
        {
            bChanged = true;
        }
    }
    return bChanged;
}

bool
vmxDeckClientStateMoveSelection
(
    vmxDeckClientState_t *pState,
    int32_t               delta
)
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

bool
vmxDeckClientStateGetSelected
(
    const vmxDeckClientState_t *pState,
    vmxDeckClientItemRef_t     *pOutRef
)
{
    if ((pState == NULL) || (pOutRef == NULL) || !pState->bHasSelection ||
        (pState->selectedIndex >= pState->itemCount))
    {
        return false;
    }
    *pOutRef = pState->items[pState->selectedIndex];
    return true;
}

vmxDeckClientDevice_t *
vmxDeckClientStateFindDevice
(
    vmxDeckClientState_t *pState,
    uint16_t              handle
)
{
    if ((pState == NULL) || (handle == VMXDECK_INVALID_HANDLE))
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

const vmxDeckClientDevice_t *
vmxDeckClientStateFindDeviceConst
(
    const vmxDeckClientState_t *pState,
    uint16_t                    handle
)
{
    if ((pState == NULL) || (handle == VMXDECK_INVALID_HANDLE))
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

vmxDeckClientSession_t *
vmxDeckClientStateFindSession
(
    vmxDeckClientState_t *pState,
    uint16_t              handle
)
{
    if ((pState == NULL) || (handle == VMXDECK_INVALID_HANDLE))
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

const vmxDeckClientSession_t *
vmxDeckClientStateFindSessionConst
(
    const vmxDeckClientState_t *pState,
    uint16_t                    handle
)
{
    if ((pState == NULL) || (handle == VMXDECK_INVALID_HANDLE))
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

uint8_t
vmxDeckUq115ToPercent
(
    vmxDeckUq115_t value
)
{
    uint32_t clamped = (uint32_t)vmxDeckUq115Clamp(value);
    uint32_t pct = ((clamped * 100U) + ((uint32_t)VMXDECK_UQ1_15_ONE / 2U)) /
                   VMXDECK_UQ1_15_ONE;
    return (pct > 100U) ? 100U : (uint8_t)pct;
}

vmxDeckUq115_t
vmxDeckUq115FromPercent
(
    uint8_t percent
)
{
    if (percent == 0U)
    {
        return VMXDECK_UQ1_15_ZERO;
    }
    if (percent >= 100U)
    {
        return VMXDECK_UQ1_15_ONE;
    }
    return (vmxDeckUq115_t)((((uint32_t)percent * VMXDECK_UQ1_15_ONE) + 50U) /
                            100U);
}

/* ==== Static Function Implementations ===================================== */

static void
s_updatePeakSample
(
    vmxDeckUq115_t *pPeak,
    vmxDeckUq115_t *pPeakHold,
    uint16_t       *pHoldAgeMs,
    vmxDeckUq115_t  newPeak
)
{
    vmxDeckUq115_t clamped = vmxDeckUq115Clamp(newPeak);
    *pPeak                 = clamped;
    if (clamped >= *pPeakHold)
    {
        *pPeakHold  = clamped;
        *pHoldAgeMs = 0U;
    }
}

static bool
s_decayPeakHold
(
    const vmxDeckUq115_t *pPeak,
    vmxDeckUq115_t       *pPeakHold,
    uint16_t             *pHoldAgeMs,
    uint32_t              dtMs
)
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
    if (age < VMXDECK_CLIENT_PEAK_HOLD_MS)
    {
        *pHoldAgeMs = (uint16_t)age;
        return false;
    }

    *pHoldAgeMs = VMXDECK_CLIENT_PEAK_HOLD_MS;

    /* Smooth decay: ~0.75 full-scale per second (24 UQ1.15 units per ms). */
    uint32_t drop = dtMs * 24U;
    if (drop == 0U)
    {
        drop = 1U;
    }

    vmxDeckUq115_t next = (*pPeakHold > drop)
                              ? (vmxDeckUq115_t)((uint32_t)*pPeakHold - drop)
                              : 0U;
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

static void
s_reconcileSelection
(
    vmxDeckClientState_t *pState
)
{
    if (pState->itemCount == 0U)
    {
        pState->bHasSelection     = false;
        pState->selectedIndex     = 0U;
        pState->selectedHandle    = VMXDECK_INVALID_HANDLE;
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
static void
s_rebuildItemList
(
    vmxDeckClientState_t *pState
)
{
    pState->itemCount = 0U;

    bool bDevAdded[VMXDECK_CLIENT_MAX_DEVICES];
    bool bSessAdded[VMXDECK_CLIENT_MAX_SESSIONS];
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

            if (pState->itemCount < VMXDECK_CLIENT_MAX_ITEMS)
            {
                vmxDeckClientItemRef_t *pRef =
                    &pState->items[pState->itemCount++];
                pRef->bIsDevice = true;
                pRef->slot      = d;
                pRef->handle    = pState->devices[d].handle;
            }
            bDevAdded[d] = true;

            /* Append child sessions belonging to this device. */
            uint16_t devH = pState->devices[d].handle;
            for (uint8_t s = 0U; s < pState->sessionCount; ++s)
            {
                if (!bSessAdded[s] &&
                    (pState->sessions[s].deviceHandle == devH))
                {
                    if (pState->itemCount < VMXDECK_CLIENT_MAX_ITEMS)
                    {
                        vmxDeckClientItemRef_t *pSref =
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
        if (!bSessAdded[s] && (pState->itemCount < VMXDECK_CLIENT_MAX_ITEMS))
        {
            vmxDeckClientItemRef_t *pSref = &pState->items[pState->itemCount++];
            pSref->bIsDevice              = false;
            pSref->slot                   = s;
            pSref->handle                 = pState->sessions[s].handle;
            bSessAdded[s]                 = true;
        }
    }

    s_reconcileSelection(pState);
}

static void
s_insertOrUpdateDevice
(
    vmxDeckClientState_t       *pState,
    const vmxDeckDeviceAdded_t *pMsg
)
{
    vmxDeckClientDevice_t *pDev =
        vmxDeckClientStateFindDevice(pState, pMsg->deviceHandle);
    if (pDev == NULL)
    {
        if (pState->deviceCount >= VMXDECK_CLIENT_MAX_DEVICES)
        {
            return;
        }
        pDev = &pState->devices[pState->deviceCount++];
        memset(pDev, 0, sizeof(*pDev));
    }

    pDev->handle     = pMsg->deviceHandle;
    pDev->state      = pMsg->state;
    pDev->bIsDefault = pMsg->bIsDefault;
    pDev->volume     = vmxDeckUq115Clamp(pMsg->volume);
    pDev->bIsMuted   = pMsg->bIsMuted;
    vmxDeckCopyName(pDev->name, &pDev->nameLen, pMsg->name, pMsg->nameLen);
}

static void
s_removeDevice
(
    vmxDeckClientState_t *pState,
    uint16_t              handle
)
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

static void
s_insertOrUpdateSession
(
    vmxDeckClientState_t        *pState,
    const vmxDeckSessionAdded_t *pMsg
)
{
    vmxDeckClientSession_t *pSess =
        vmxDeckClientStateFindSession(pState, pMsg->sessionHandle);
    if (pSess == NULL)
    {
        if (pState->sessionCount >= VMXDECK_CLIENT_MAX_SESSIONS)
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
    pSess->volume            = vmxDeckUq115Clamp(pMsg->volume);
    pSess->bIsMuted          = pMsg->bIsMuted;
    vmxDeckCopyName(pSess->name, &pSess->nameLen, pMsg->name, pMsg->nameLen);
}

static void
s_removeSession
(
    vmxDeckClientState_t *pState,
    uint16_t              handle
)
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

static bool
s_applyDeviceUpdated
(
    vmxDeckClientState_t         *pState,
    const vmxDeckDeviceUpdated_t *pUpdate
)
{
    vmxDeckClientDevice_t *pDev =
        vmxDeckClientStateFindDevice(pState, pUpdate->deviceHandle);
    if (pDev == NULL)
    {
        return false;
    }

    bool bReorder = false;
    if ((pUpdate->fieldMask & VMXDECK_DEV_FIELD_NAME) != 0U)
    {
        vmxDeckCopyName(
            pDev->name, &pDev->nameLen, pUpdate->name, pUpdate->nameLen
        );
    }
    if ((pUpdate->fieldMask & VMXDECK_DEV_FIELD_STATE) != 0U)
    {
        pDev->state = pUpdate->state;
    }
    if (((pUpdate->fieldMask & VMXDECK_DEV_FIELD_DEFAULT) != 0U) &&
        (pDev->bIsDefault != pUpdate->bIsDefault))
    {
        pDev->bIsDefault = pUpdate->bIsDefault;
        bReorder         = true;
    }
    if ((pUpdate->fieldMask & VMXDECK_DEV_FIELD_VOLUME) != 0U)
    {
        pDev->volume = vmxDeckUq115Clamp(pUpdate->volume);
    }
    if ((pUpdate->fieldMask & VMXDECK_DEV_FIELD_MUTE) != 0U)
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

static bool
s_applySessionUpdated
(
    vmxDeckClientState_t          *pState,
    const vmxDeckSessionUpdated_t *pUpdate
)
{
    vmxDeckClientSession_t *pSess =
        vmxDeckClientStateFindSession(pState, pUpdate->sessionHandle);
    if (pSess == NULL)
    {
        return false;
    }

    if ((pUpdate->fieldMask & VMXDECK_SESS_FIELD_NAME) != 0U)
    {
        vmxDeckCopyName(
            pSess->name, &pSess->nameLen, pUpdate->name, pUpdate->nameLen
        );
    }
    if ((pUpdate->fieldMask & VMXDECK_SESS_FIELD_STATE) != 0U)
    {
        pSess->state = pUpdate->state;
    }
    if ((pUpdate->fieldMask & VMXDECK_SESS_FIELD_CONTROL_CAPABILITY) != 0U)
    {
        pSess->controlCapability = pUpdate->controlCapability;
    }
    if ((pUpdate->fieldMask & VMXDECK_SESS_FIELD_VOLUME) != 0U)
    {
        pSess->volume = vmxDeckUq115Clamp(pUpdate->volume);
    }
    if ((pUpdate->fieldMask & VMXDECK_SESS_FIELD_MUTE) != 0U)
    {
        pSess->bIsMuted = pUpdate->bIsMuted;
    }
    pState->revision++;
    return true;
}

static bool
s_applyPeakBatch
(
    vmxDeckClientState_t     *pState,
    const vmxDeckPeakBatch_t *pBatch
)
{
    bool bChanged = false;
    for (uint8_t i = 0U; i < pBatch->count; ++i)
    {
        const vmxDeckPeakEntry_t *pEntry = &pBatch->entries[i];
        if (pEntry->kind == (uint8_t)VMXDECK_PEAK_TARGET_DEVICE)
        {
            vmxDeckClientDevice_t *pDev =
                vmxDeckClientStateFindDevice(pState, pEntry->handle);
            if (pDev != NULL)
            {
                s_updatePeakSample(
                    &pDev->peak, &pDev->peakHold, &pDev->peakHoldAgeMs,
                    pEntry->peak
                );
                bChanged = true;
            }
        }
        else if (pEntry->kind == (uint8_t)VMXDECK_PEAK_TARGET_SESSION)
        {
            vmxDeckClientSession_t *pSess =
                vmxDeckClientStateFindSession(pState, pEntry->handle);
            if (pSess != NULL)
            {
                s_updatePeakSample(
                    &pSess->peak, &pSess->peakHold, &pSess->peakHoldAgeMs,
                    pEntry->peak
                );
                bChanged = true;
            }
        }
    }
    return bChanged;
}
