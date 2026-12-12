/**
 * @file client_proto.c
 * @brief Implementation of the C11 embedded client protocol state machine.
 */

/* ==== Application Includes ================================================ */

#include <vmxdeck/client_core/client_proto.h>

/* ==== Library Includes ==================================================== */

#include <vmxdeck/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct rxCtx
{
    vmxDeckClientProto_t *pProto;
    uint32_t              nowMs;
} rxCtx_t;

/* ==== Forward Declarations ================================================ */

static bool s_sendMessage(vmxDeckClientProto_t *pProto, vmxDeckMessage_t *pMsg);
static bool s_sendClientHello(vmxDeckClientProto_t *pProto, uint32_t nowMs);
static void s_flushPendingVolume(vmxDeckClientProto_t *pProto, uint32_t nowMs);
static void s_holdVolume(
    vmxDeckClientProto_t *pProto,
    bool                  bIsDevice,
    uint16_t              handle,
    vmxDeckUq115_t        volume,
    uint32_t              nowMs
);
static void s_releaseVolumeHold(vmxDeckClientProto_t *pProto);
static void
s_applyHostVolume(vmxDeckClientProto_t *pProto, const vmxDeckMessage_t *pMsg);
static void
s_onDecodedFrame(const uint8_t *pPacket, size_t packetLen, void *pUserData);

/* ==== Public Function Implementations ===================================== */

void
vmxDeckClientProtoInit
(
    vmxDeckClientProto_t *pProto,
    vmxDeckClientState_t *pState,
    vmxDeckClientTxFn_t   pTxFn,
    void                 *pTxUserData
)
{
    if (pProto == NULL)
    {
        return;
    }
    memset(pProto, 0, sizeof(*pProto));
    vmxDeckFrameDecoderInit(&pProto->decoder);

    pProto->pState                = pState;
    pProto->pTxFn                 = pTxFn;
    pProto->pTxUserData           = pTxUserData;
    pProto->linkState             = VMXDECK_LINK_DISCONNECTED;
    pProto->diag.linkState        = VMXDECK_LINK_DISCONNECTED;
    pProto->requestedPeakPeriodMs = VMXDECK_CLIENT_DEFAULT_PEAK_MS;
    /* Force immediate CLIENT_HELLO on first tick even at nowMs == 0. */
    pProto->lastHelloTxMs = (uint32_t)(0U - VMXDECK_CLIENT_HELLO_RETRY_MS);
    pProto->lastVolTxMs   = (uint32_t)(0U - VMXDECK_CLIENT_VOL_COALESCE_MS);
}

bool
vmxDeckClientProtoFeedBytes
(
    vmxDeckClientProto_t *pProto,
    const uint8_t        *pData,
    size_t                len,
    uint32_t              nowMs
)
{
    if ((pProto == NULL) || (pData == NULL) || (len == 0U))
    {
        return false;
    }

    pProto->bStateDirty = false;
    rxCtx_t ctx;
    ctx.pProto = pProto;
    ctx.nowMs  = nowMs;

    vmxDeckFrameDecoderFeed(
        &pProto->decoder, pData, len, s_onDecodedFrame, &ctx
    );
    return pProto->bStateDirty;
}

bool
vmxDeckClientProtoTick
(
    vmxDeckClientProto_t *pProto,
    uint32_t              nowMs
)
{
    if (pProto == NULL)
    {
        return false;
    }

    pProto->bStateDirty = false;

    if ((pProto->linkState == VMXDECK_LINK_DISCONNECTED) ||
        (pProto->linkState == VMXDECK_LINK_HANDSHAKING))
    {
        if ((nowMs - pProto->lastHelloTxMs) >= VMXDECK_CLIENT_HELLO_RETRY_MS)
        {
            (void)s_sendClientHello(pProto, nowMs);
        }
        return pProto->bStateDirty;
    }

    /* Connected (SYNCING or READY): check link timeout. */
    if (pProto->bRxSeen &&
        ((nowMs - pProto->lastRxMs) >= VMXDECK_CLIENT_LINK_TIMEOUT_MS))
    {
        (void)vmxDeckClientProtoNotifyLinkDown(pProto, nowMs);
        (void)s_sendClientHello(pProto, nowMs);
        return true;
    }

    /* Flush any coalesced volume command once throttle window elapses. */
    if (pProto->bVolPending &&
        ((nowMs - pProto->lastVolTxMs) >= VMXDECK_CLIENT_VOL_COALESCE_MS))
    {
        s_flushPendingVolume(pProto, nowMs);
    }

    /* Let the host's value win once the user has stopped changing it. */
    if (pProto->bVolHeld && !pProto->bVolPending &&
        ((nowMs - pProto->volHeldSinceMs) >= VMXDECK_CLIENT_VOL_HOLD_MS))
    {
        s_releaseVolumeHold(pProto);
    }

    /* Periodic keepalive PING when READY. */
    if ((pProto->linkState == VMXDECK_LINK_READY) &&
        ((nowMs - pProto->lastPingTxMs) >= VMXDECK_CLIENT_PING_INTERVAL_MS))
    {
        (void)vmxDeckClientProtoSendPing(pProto, nowMs);
    }

    return pProto->bStateDirty;
}

bool
vmxDeckClientProtoNotifyLinkDown
(
    vmxDeckClientProto_t *pProto,
    uint32_t              nowMs
)
{
    if (pProto == NULL)
    {
        return false;
    }

    bool bWasActive = (pProto->linkState == VMXDECK_LINK_SYNCING) ||
                      (pProto->linkState == VMXDECK_LINK_READY);
    bool bChanged   = (pProto->linkState != VMXDECK_LINK_DISCONNECTED);

    pProto->linkState      = VMXDECK_LINK_DISCONNECTED;
    pProto->diag.linkState = VMXDECK_LINK_DISCONNECTED;
    if (bWasActive)
    {
        pProto->diag.reconnects++;
    }
    pProto->bVolPending = false;
    pProto->bVolHeld    = false;
    pProto->bRxSeen     = false;
    /* Pace next automatic CLIENT_HELLO retry cleanly from nowMs. */
    pProto->lastHelloTxMs = nowMs;
    vmxDeckFrameDecoderReset(&pProto->decoder);
    if (pProto->pState != NULL)
    {
        vmxDeckClientStateClear(pProto->pState);
    }
    if (bChanged)
    {
        pProto->bStateDirty = true;
    }
    return bChanged;
}

bool
vmxDeckClientProtoRequestHelloNow
(
    vmxDeckClientProto_t *pProto,
    uint32_t              nowMs
)
{
    if (pProto == NULL)
    {
        return false;
    }
    if ((pProto->linkState != VMXDECK_LINK_DISCONNECTED) &&
        (pProto->linkState != VMXDECK_LINK_HANDSHAKING))
    {
        return false;
    }
    pProto->bStateDirty = false;
    bool bSent          = s_sendClientHello(pProto, nowMs);
    return bSent || pProto->bStateDirty;
}

void
vmxDeckClientProtoRequestVolume
(
    vmxDeckClientProto_t *pProto,
    bool                  bIsDevice,
    uint16_t              handle,
    vmxDeckUq115_t        volume,
    uint32_t              nowMs
)
{
    if ((pProto == NULL) || (handle == VMXDECK_INVALID_HANDLE))
    {
        return;
    }

    vmxDeckUq115_t clamped = vmxDeckUq115Clamp(volume);

    /*
     * Apply optimistically to local mirror so UI responds on the very next
     * frame.
     */
    if (pProto->pState != NULL)
    {
        if (bIsDevice)
        {
            vmxDeckClientDevice_t *pDev =
                vmxDeckClientStateFindDevice(pProto->pState, handle);
            if (pDev != NULL)
            {
                pDev->volume = clamped;
                pProto->pState->revision++;
            }
        }
        else
        {
            vmxDeckClientSession_t *pSess =
                vmxDeckClientStateFindSession(pProto->pState, handle);
            if (pSess != NULL)
            {
                pSess->volume = clamped;
                pProto->pState->revision++;
            }
        }
    }

    /*
     * If target switched while a previous target's volume was pending, flush
     * the old one first.
     */
    if (pProto->bVolPending && ((pProto->bVolPendingIsDevice != bIsDevice) ||
                                (pProto->volPendingHandle != handle)))
    {
        s_flushPendingVolume(pProto, nowMs);
    }

    s_holdVolume(pProto, bIsDevice, handle, clamped, nowMs);

    pProto->bVolPending         = true;
    pProto->bVolPendingIsDevice = bIsDevice;
    pProto->volPendingHandle    = handle;
    pProto->volPendingValue     = clamped;

    if ((nowMs - pProto->lastVolTxMs) >= VMXDECK_CLIENT_VOL_COALESCE_MS)
    {
        s_flushPendingVolume(pProto, nowMs);
    }
}

bool
vmxDeckClientProtoSendMute
(
    vmxDeckClientProto_t *pProto,
    bool                  bIsDevice,
    uint16_t              handle,
    bool                  bIsMuted
)
{
    if ((pProto == NULL) || (handle == VMXDECK_INVALID_HANDLE))
    {
        return false;
    }

    /* Apply optimistically. */
    if (pProto->pState != NULL)
    {
        if (bIsDevice)
        {
            vmxDeckClientDevice_t *pDev =
                vmxDeckClientStateFindDevice(pProto->pState, handle);
            if (pDev != NULL)
            {
                pDev->bIsMuted = bIsMuted ? 1U : 0U;
                pProto->pState->revision++;
            }
        }
        else
        {
            vmxDeckClientSession_t *pSess =
                vmxDeckClientStateFindSession(pProto->pState, handle);
            if (pSess != NULL)
            {
                pSess->bIsMuted = bIsMuted ? 1U : 0U;
                pProto->pState->revision++;
            }
        }
    }

    if (pProto->linkState != VMXDECK_LINK_READY)
    {
        return false;
    }

    vmxDeckMessage_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msgType      = bIsDevice ? (uint8_t)VMXDECK_MSG_SET_DEVICE_MUTE
                                        : (uint8_t)VMXDECK_MSG_SET_SESSION_MUTE;
    msg.header.flags        = VMXDECK_FLAG_ACK_REQUESTED;
    msg.body.setMute.handle = handle;
    msg.body.setMute.bIsMuted = bIsMuted ? 1U : 0U;
    return s_sendMessage(pProto, &msg);
}

bool
vmxDeckClientProtoSendPeakPeriod
(
    vmxDeckClientProto_t *pProto,
    uint16_t              periodMs
)
{
    if (pProto == NULL)
    {
        return false;
    }

    pProto->requestedPeakPeriodMs   = periodMs;
    pProto->diag.activePeakPeriodMs = periodMs;

    if (pProto->linkState != VMXDECK_LINK_READY)
    {
        return false;
    }

    vmxDeckMessage_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msgType              = (uint8_t)VMXDECK_MSG_SET_PEAK_PERIOD;
    msg.header.flags                = VMXDECK_FLAG_ACK_REQUESTED;
    msg.body.setPeakPeriod.periodMs = periodMs;
    return s_sendMessage(pProto, &msg);
}

bool
vmxDeckClientProtoSendSnapshotRequest
(
    vmxDeckClientProto_t *pProto
)
{
    if ((pProto == NULL) || (pProto->linkState != VMXDECK_LINK_READY))
    {
        return false;
    }

    vmxDeckMessage_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msgType = (uint8_t)VMXDECK_MSG_REQUEST_SNAPSHOT;
    msg.header.flags   = VMXDECK_FLAG_NONE;
    return s_sendMessage(pProto, &msg);
}

bool
vmxDeckClientProtoSendPing
(
    vmxDeckClientProto_t *pProto,
    uint32_t              nowMs
)
{
    if (pProto == NULL)
    {
        return false;
    }

    vmxDeckMessage_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msgType            = (uint8_t)VMXDECK_MSG_PING;
    msg.header.flags              = VMXDECK_FLAG_NONE;
    msg.body.pingPong.timestampMs = nowMs;
    pProto->lastPingTxMs          = nowMs;
    return s_sendMessage(pProto, &msg);
}

void
vmxDeckClientProtoGetDiag
(
    const vmxDeckClientProto_t *pProto,
    vmxDeckClientDiag_t        *pOutDiag
)
{
    if ((pProto == NULL) || (pOutDiag == NULL))
    {
        return;
    }
    *pOutDiag                  = pProto->diag;
    pOutDiag->linkState        = pProto->linkState;
    pOutDiag->rxFrames         = pProto->decoder.framesOk;
    pOutDiag->rxCrcErrors      = pProto->decoder.crcErrors;
    pOutDiag->rxCobsErrors     = pProto->decoder.cobsErrors;
    pOutDiag->rxLengthErrors   = pProto->decoder.lengthErrors;
    pOutDiag->rxOverflowErrors = pProto->decoder.overflowErrors;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_sendMessage
(
    vmxDeckClientProto_t *pProto,
    vmxDeckMessage_t     *pMsg
)
{
    if ((pProto == NULL) || (pProto->pTxFn == NULL))
    {
        return false;
    }

    pMsg->header.version = VMXDECK_PROTOCOL_VERSION;
    pMsg->header.seq     = pProto->txSeq++;

    size_t frameLen = 0U;
    if (vmxDeckEncodeMessage(
            pMsg, pProto->txFrameBuf, sizeof(pProto->txFrameBuf), &frameLen
        ) != VMXDECK_STATUS_OK)
    {
        return false;
    }

    if (pProto->pTxFn(pProto->txFrameBuf, frameLen, pProto->pTxUserData))
    {
        pProto->diag.txFrames++;
        return true;
    }
    return false;
}

static bool
s_sendClientHello
(
    vmxDeckClientProto_t *pProto,
    uint32_t              nowMs
)
{
    vmxDeckMessage_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msgType = (uint8_t)VMXDECK_MSG_CLIENT_HELLO;
    msg.header.flags   = VMXDECK_FLAG_NONE;
    msg.body.clientHello.maxFrameSize =
        (uint16_t)VMXDECK_MAX_ENCODED_FRAME_SIZE;
    msg.body.clientHello.requestedPeakPeriodMs = pProto->requestedPeakPeriodMs;
    msg.body.clientHello.capabilities          = 0U;

    pProto->lastHelloTxMs = nowMs;
    if (pProto->linkState == VMXDECK_LINK_DISCONNECTED)
    {
        pProto->linkState      = VMXDECK_LINK_HANDSHAKING;
        pProto->diag.linkState = VMXDECK_LINK_HANDSHAKING;
        pProto->bStateDirty    = true;
    }
    return s_sendMessage(pProto, &msg);
}

static void
s_flushPendingVolume
(
    vmxDeckClientProto_t *pProto,
    uint32_t              nowMs
)
{
    if (!pProto->bVolPending)
    {
        return;
    }

    vmxDeckMessage_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msgType        = pProto->bVolPendingIsDevice
                                    ? (uint8_t)VMXDECK_MSG_SET_DEVICE_VOLUME
                                    : (uint8_t)VMXDECK_MSG_SET_SESSION_VOLUME;
    msg.header.flags          = VMXDECK_FLAG_NONE;
    msg.body.setVolume.handle = pProto->volPendingHandle;
    msg.body.setVolume.volume = vmxDeckUq115Clamp(pProto->volPendingValue);

    pProto->bVolPending = false;
    pProto->lastVolTxMs = nowMs;

    if (pProto->linkState == VMXDECK_LINK_READY)
    {
        (void)s_sendMessage(pProto, &msg);
    }
}

static void
s_onDecodedFrame
(
    const uint8_t *pPacket,
    size_t         packetLen,
    void          *pUserData
)
{
    rxCtx_t              *pCtx   = (rxCtx_t *)pUserData;
    vmxDeckClientProto_t *pProto = pCtx->pProto;

    vmxDeckMessage_t msg;
    if (vmxDeckDecodePacket(pPacket, packetLen, &msg) != VMXDECK_STATUS_OK)
    {
        pProto->diag.rxDecodeErrors++;
        return;
    }

    pProto->lastRxMs = pCtx->nowMs;
    pProto->bRxSeen  = true;

    switch ((vmxDeckMsgType_t)msg.header.msgType)
    {
        case VMXDECK_MSG_SERVER_HELLO:
            pProto->diag.sessionEpoch = msg.body.serverHello.sessionEpoch;
            pProto->diag.activePeakPeriodMs =
                msg.body.serverHello.activePeakPeriodMs;
            pProto->linkState      = VMXDECK_LINK_SYNCING;
            pProto->diag.linkState = VMXDECK_LINK_SYNCING;
            pProto->lastPingTxMs   = pCtx->nowMs;
            pProto->bStateDirty    = true;
            break;

        case VMXDECK_MSG_PING:
        {
            vmxDeckMessage_t pong;
            memset(&pong, 0, sizeof(pong));
            pong.header.msgType            = (uint8_t)VMXDECK_MSG_PONG;
            pong.header.flags              = VMXDECK_FLAG_NONE;
            pong.body.pingPong.timestampMs = msg.body.pingPong.timestampMs;
            (void)s_sendMessage(pProto, &pong);
            break;
        }

        case VMXDECK_MSG_PONG:
        {
            uint32_t sent = msg.body.pingPong.timestampMs;
            pProto->diag.lastRttMs =
                (pCtx->nowMs >= sent) ? (pCtx->nowMs - sent) : 0U;
            break;
        }

        case VMXDECK_MSG_ACK: pProto->diag.acksOk++; break;

        case VMXDECK_MSG_NACK: pProto->diag.nacks++; break;

        case VMXDECK_MSG_SERVER_GOODBYE:
            (void)vmxDeckClientProtoNotifyLinkDown(pProto, pCtx->nowMs);
            pProto->bStateDirty = true;
            break;

        case VMXDECK_MSG_SNAPSHOT_BEGIN:
            /* A fresh snapshot is the host's whole truth: nothing to hold. */
            pProto->bVolHeld = false;
            if ((pProto->pState != NULL) &&
                vmxDeckClientStateApplyMessage(pProto->pState, &msg))
            {
                pProto->bStateDirty = true;
            }
            if (pProto->linkState == VMXDECK_LINK_HANDSHAKING)
            {
                pProto->linkState      = VMXDECK_LINK_SYNCING;
                pProto->diag.linkState = VMXDECK_LINK_SYNCING;
                pProto->bStateDirty    = true;
            }
            break;

        case VMXDECK_MSG_SNAPSHOT_END:
            if ((pProto->pState != NULL) &&
                vmxDeckClientStateApplyMessage(pProto->pState, &msg))
            {
                pProto->bStateDirty = true;
            }
            pProto->linkState      = VMXDECK_LINK_READY;
            pProto->diag.linkState = VMXDECK_LINK_READY;
            pProto->bStateDirty    = true;
            break;

        case VMXDECK_MSG_DEVICE_UPDATED:
        case VMXDECK_MSG_SESSION_UPDATED:
            s_applyHostVolume(pProto, &msg);
            break;

        default:
            if ((pProto->pState != NULL) &&
                vmxDeckClientStateApplyMessage(pProto->pState, &msg))
            {
                pProto->bStateDirty = true;
            }
            break;
    }
}

static void
s_holdVolume
(
    vmxDeckClientProto_t *pProto,
    bool                  bIsDevice,
    uint16_t              handle,
    vmxDeckUq115_t        volume,
    uint32_t              nowMs
)
{
    /* A new target: the old one's hold ends, so the host's value shows. */
    if (pProto->bVolHeld && ((pProto->bVolHeldIsDevice != bIsDevice) ||
                             (pProto->volHeldHandle != handle)))
    {
        s_releaseVolumeHold(pProto);
    }
    if (!pProto->bVolHeld)
    {
        pProto->bVolHeldHostSeen = false;
    }
    pProto->bVolHeld         = true;
    pProto->bVolHeldIsDevice = bIsDevice;
    pProto->volHeldHandle    = handle;
    pProto->volHeldValue     = volume;
    pProto->volHeldSinceMs   = nowMs;
}

static void
s_releaseVolumeHold
(
    vmxDeckClientProto_t *pProto
)
{
    if (!pProto->bVolHeld)
    {
        return;
    }
    pProto->bVolHeld = false;
    if (!pProto->bVolHeldHostSeen || (pProto->pState == NULL))
    {
        return;
    }

    /* Show the host's last word on the volume, if it differs. */
    vmxDeckUq115_t *pVolume = NULL;
    if (pProto->bVolHeldIsDevice)
    {
        vmxDeckClientDevice_t *pDev =
            vmxDeckClientStateFindDevice(pProto->pState, pProto->volHeldHandle);
        pVolume = (pDev != NULL) ? &pDev->volume : NULL;
    }
    else
    {
        vmxDeckClientSession_t *pSess = vmxDeckClientStateFindSession(
            pProto->pState, pProto->volHeldHandle
        );
        pVolume = (pSess != NULL) ? &pSess->volume : NULL;
    }
    if ((pVolume != NULL) && (*pVolume != pProto->volHeldHostValue))
    {
        *pVolume = pProto->volHeldHostValue;
        pProto->pState->revision++;
        pProto->bStateDirty = true;
    }
}

static void
s_applyHostVolume
(
    vmxDeckClientProto_t   *pProto,
    const vmxDeckMessage_t *pMsg
)
{
    if (pProto->pState == NULL)
    {
        return;
    }

    bool bIsDevice =
        (pMsg->header.msgType == (uint8_t)VMXDECK_MSG_DEVICE_UPDATED);
    uint16_t       handle  = 0U;
    bool           bHasVol = false;
    vmxDeckUq115_t hostVol = 0U;
    if (bIsDevice)
    {
        handle  = pMsg->body.deviceUpdated.deviceHandle;
        bHasVol = (pMsg->body.deviceUpdated.fieldMask &
                   VMXDECK_DEV_FIELD_VOLUME) != 0U;
        hostVol = vmxDeckUq115Clamp(pMsg->body.deviceUpdated.volume);
    }
    else
    {
        handle  = pMsg->body.sessionUpdated.sessionHandle;
        bHasVol = (pMsg->body.sessionUpdated.fieldMask &
                   VMXDECK_SESS_FIELD_VOLUME) != 0U;
        hostVol = vmxDeckUq115Clamp(pMsg->body.sessionUpdated.volume);
    }

    bool bHeld = bHasVol && pProto->bVolHeld &&
                 (pProto->bVolHeldIsDevice == bIsDevice) &&
                 (pProto->volHeldHandle == handle);

    if (!vmxDeckClientStateApplyMessage(pProto->pState, pMsg))
    {
        return;
    }
    pProto->bStateDirty = true;
    if (!bHeld)
    {
        return;
    }

    pProto->bVolHeldHostSeen = true;
    pProto->volHeldHostValue = hostVol;

    /*
     * The host caught up with what was asked: nothing left to hold. (Within
     * a couple of LSBs, for hosts that round through float; 1% is ~328.)
     */
    int32_t diff = (int32_t)hostVol - (int32_t)pProto->volHeldValue;
    if ((diff >= -2) && (diff <= 2) && !pProto->bVolPending)
    {
        pProto->bVolHeld = false;
        return;
    }

    /* An earlier value, still in flight: keep showing the user's. */
    if (bIsDevice)
    {
        vmxDeckClientDevice_t *pDev =
            vmxDeckClientStateFindDevice(pProto->pState, handle);
        if (pDev != NULL)
        {
            pDev->volume = pProto->volHeldValue;
        }
    }
    else
    {
        vmxDeckClientSession_t *pSess =
            vmxDeckClientStateFindSession(pProto->pState, handle);
        if (pSess != NULL)
        {
            pSess->volume = pProto->volHeldValue;
        }
    }
}
