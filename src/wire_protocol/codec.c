/**
 * @file codec.c
 * @brief Little-endian packet serialization, validation, and deserialization
 *        for `vmxDeckMessage_t`.
 */

/* ==== Application Includes ================================================ */

#include <vmxdeck/wire_protocol/codec.h>

/* ==== Library Includes ==================================================== */

#include <vmxdeck/wire_protocol/frame.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Internal Types ====================================================== */

/** @brief Bounds-checked cursor for little-endian packet serialization. */
typedef struct vmxDeckWriter
{
    uint8_t *pBuf;
    size_t   cap;
    size_t   pos;
} vmxDeckWriter_t;

/** @brief Bounds-checked cursor for little-endian packet deserialization. */
typedef struct vmxDeckReader
{
    const uint8_t *pBuf;
    size_t         len;
    size_t         pos;
} vmxDeckReader_t;

/* ==== Forward Declarations ================================================ */

static bool s_writeU8(vmxDeckWriter_t *pWriter, uint8_t value);
static bool s_writeBoolU8(vmxDeckWriter_t *pWriter, uint8_t value);
static bool s_writeU16(vmxDeckWriter_t *pWriter, uint16_t value);
static bool s_writeU32(vmxDeckWriter_t *pWriter, uint32_t value);
static bool
s_writeBytes(vmxDeckWriter_t *pWriter, const void *pSrc, size_t count);
static bool
s_writeName(vmxDeckWriter_t *pWriter, const char *pSrc, uint8_t nameLen);

static bool s_readU8(vmxDeckReader_t *pReader, uint8_t *pOut);
static bool s_readU16(vmxDeckReader_t *pReader, uint16_t *pOut);
static bool s_readU32(vmxDeckReader_t *pReader, uint32_t *pOut);
static bool s_readBoolU8(vmxDeckReader_t *pReader, uint8_t *pOut);
static bool s_readUq115(vmxDeckReader_t *pReader, vmxDeckUq115_t *pOut);
static bool s_readName(vmxDeckReader_t *pReader, char *pDst, uint8_t *pOutLen);

static bool s_isValidDeviceState(uint8_t state);
static bool s_isValidSessionState(uint8_t state);
static bool s_isValidControlCapability(uint8_t capability);

static bool
s_encodeDeviceAdded(vmxDeckWriter_t *pWriter, const vmxDeckDeviceAdded_t *pDev);
static bool s_encodeDeviceUpdated(
    vmxDeckWriter_t              *pWriter,
    const vmxDeckDeviceUpdated_t *pDev
);
static bool s_encodeSessionAdded(
    vmxDeckWriter_t             *pWriter,
    const vmxDeckSessionAdded_t *pSess
);
static bool s_encodeSessionUpdated(
    vmxDeckWriter_t               *pWriter,
    const vmxDeckSessionUpdated_t *pSess
);
static bool
s_encodePeakBatch(vmxDeckWriter_t *pWriter, const vmxDeckPeakBatch_t *pBatch);

static bool
s_decodeDeviceAdded(vmxDeckReader_t *pReader, vmxDeckDeviceAdded_t *pDev);
static bool
s_decodeDeviceUpdated(vmxDeckReader_t *pReader, vmxDeckDeviceUpdated_t *pDev);
static bool
s_decodeSessionAdded(vmxDeckReader_t *pReader, vmxDeckSessionAdded_t *pSess);
static bool s_decodeSessionUpdated(
    vmxDeckReader_t         *pReader,
    vmxDeckSessionUpdated_t *pSess
);
static bool
s_decodePeakBatch(vmxDeckReader_t *pReader, vmxDeckPeakBatch_t *pBatch);

/* ==== Public Function Implementations ===================================== */

void
vmxDeckCopyName
(
    char       *pDst,
    uint8_t    *pOutLen,
    const char *pSrc,
    size_t      srcLen
)
{
    if ((pDst == NULL) || (pOutLen == NULL))
    {
        return;
    }

    if ((pSrc == NULL) || (srcLen == 0U))
    {
        pDst[0]  = '\0';
        *pOutLen = 0U;
        return;
    }

    size_t copyLen =
        (srcLen > VMXDECK_MAX_NAME_LEN) ? VMXDECK_MAX_NAME_LEN : srcLen;

    /* Avoid cutting in the middle of a multi-byte UTF-8 character. */
    if (srcLen > VMXDECK_MAX_NAME_LEN)
    {
        while ((copyLen > 0U) && (((uint8_t)pSrc[copyLen] & 0xC0U) == 0x80U))
        {
            copyLen--;
        }
    }

    memcpy(pDst, pSrc, copyLen);
    pDst[copyLen] = '\0';
    *pOutLen      = (uint8_t)copyLen;
}

vmxDeckStatus_t
vmxDeckEncodePacket
(
    const vmxDeckMessage_t *pMsg,
    uint8_t                *pOutBuf,
    size_t                  outCap,
    size_t                 *pOutLen
)
{
    if ((pMsg == NULL) || (pOutBuf == NULL) || (pOutLen == NULL))
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    if (outCap < VMXDECK_HEADER_SIZE)
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    size_t          maxLen = VMXDECK_HEADER_SIZE + VMXDECK_MAX_PAYLOAD_SIZE;
    vmxDeckWriter_t writer = {
        .pBuf = pOutBuf,
        .cap  = (outCap < maxLen) ? outCap : maxLen,
        .pos  = VMXDECK_HEADER_SIZE,
    };

    bool bOk = false;

    switch ((vmxDeckMsgType_t)pMsg->header.msgType)
    {
        case VMXDECK_MSG_CLIENT_HELLO:
            bOk = s_writeU16(&writer, pMsg->body.clientHello.maxFrameSize) &&
                  s_writeU16(
                      &writer, pMsg->body.clientHello.requestedPeakPeriodMs
                  ) &&
                  s_writeU32(&writer, pMsg->body.clientHello.capabilities);
            break;

        case VMXDECK_MSG_SERVER_HELLO:
            bOk = s_writeU16(&writer, pMsg->body.serverHello.maxFrameSize) &&
                  s_writeU16(
                      &writer, pMsg->body.serverHello.activePeakPeriodMs
                  ) &&
                  s_writeU32(&writer, pMsg->body.serverHello.sessionEpoch) &&
                  s_writeU32(&writer, pMsg->body.serverHello.capabilities);
            break;

        case VMXDECK_MSG_PING:
        case VMXDECK_MSG_PONG:
            bOk = s_writeU32(&writer, pMsg->body.pingPong.timestampMs);
            break;

        case VMXDECK_MSG_REQUEST_SNAPSHOT:
        case VMXDECK_MSG_SERVER_GOODBYE: bOk = true; break;

        case VMXDECK_MSG_SNAPSHOT_BEGIN:
            bOk = s_writeU32(&writer, pMsg->body.snapshotBegin.snapshotId) &&
                  s_writeU16(&writer, pMsg->body.snapshotBegin.deviceCount) &&
                  s_writeU16(&writer, pMsg->body.snapshotBegin.sessionCount);
            break;

        case VMXDECK_MSG_SNAPSHOT_END:
            bOk = s_writeU32(&writer, pMsg->body.snapshotEnd.snapshotId);
            break;

        case VMXDECK_MSG_ACK:
        case VMXDECK_MSG_NACK:
            bOk = s_writeU8(&writer, pMsg->body.ack.refSeq) &&
                  s_writeU8(&writer, pMsg->body.ack.refMsgType) &&
                  s_writeU8(&writer, pMsg->body.ack.status);
            break;

        case VMXDECK_MSG_DEVICE_ADDED:
            bOk = s_encodeDeviceAdded(&writer, &pMsg->body.deviceAdded);
            break;

        case VMXDECK_MSG_DEVICE_REMOVED:
            bOk = s_writeU16(&writer, pMsg->body.deviceRemoved.deviceHandle);
            break;

        case VMXDECK_MSG_DEVICE_UPDATED:
            bOk = s_encodeDeviceUpdated(&writer, &pMsg->body.deviceUpdated);
            break;

        case VMXDECK_MSG_SESSION_ADDED:
            bOk = s_encodeSessionAdded(&writer, &pMsg->body.sessionAdded);
            break;

        case VMXDECK_MSG_SESSION_REMOVED:
            bOk = s_writeU16(&writer, pMsg->body.sessionRemoved.sessionHandle);
            break;

        case VMXDECK_MSG_SESSION_UPDATED:
            bOk = s_encodeSessionUpdated(&writer, &pMsg->body.sessionUpdated);
            break;

        case VMXDECK_MSG_PEAK_BATCH:
            bOk = s_encodePeakBatch(&writer, &pMsg->body.peakBatch);
            break;

        case VMXDECK_MSG_SET_DEVICE_VOLUME:
        case VMXDECK_MSG_SET_SESSION_VOLUME:
            if (pMsg->body.setVolume.volume > VMXDECK_UQ1_15_ONE)
            {
                return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
            }
            bOk = s_writeU16(&writer, pMsg->body.setVolume.handle) &&
                  s_writeU16(&writer, pMsg->body.setVolume.volume);
            break;

        case VMXDECK_MSG_SET_DEVICE_MUTE:
        case VMXDECK_MSG_SET_SESSION_MUTE:
            bOk = s_writeU16(&writer, pMsg->body.setMute.handle) &&
                  s_writeBoolU8(&writer, pMsg->body.setMute.bIsMuted);
            break;

        case VMXDECK_MSG_SET_PEAK_PERIOD:
            bOk = s_writeU16(&writer, pMsg->body.setPeakPeriod.periodMs);
            break;

        default: return VMXDECK_STATUS_ERR_UNKNOWN_MSG;
    }

    if (!bOk)
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    size_t  payloadLen = writer.pos - VMXDECK_HEADER_SIZE;
    uint8_t version = (pMsg->header.version != 0U) ? pMsg->header.version
                                                   : VMXDECK_PROTOCOL_VERSION;

    pOutBuf[0] = version;
    pOutBuf[1] = pMsg->header.msgType;
    pOutBuf[2] = pMsg->header.flags;
    pOutBuf[3] = pMsg->header.seq;
    pOutBuf[4] = (uint8_t)(payloadLen & 0xFFU);
    pOutBuf[5] = (uint8_t)((payloadLen >> 8U) & 0xFFU);

    *pOutLen = writer.pos;
    return VMXDECK_STATUS_OK;
}

vmxDeckStatus_t
vmxDeckDecodePacket
(
    const uint8_t    *pPacket,
    size_t            packetLen,
    vmxDeckMessage_t *pOutMsg
)
{
    if ((pPacket == NULL) || (pOutMsg == NULL) ||
        (packetLen < VMXDECK_HEADER_SIZE))
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    memset(pOutMsg, 0, sizeof(*pOutMsg));

    vmxDeckReader_t reader = {
        .pBuf = pPacket,
        .len  = packetLen,
        .pos  = 0U,
    };

    if (!s_readU8(&reader, &pOutMsg->header.version) ||
        !s_readU8(&reader, &pOutMsg->header.msgType) ||
        !s_readU8(&reader, &pOutMsg->header.flags) ||
        !s_readU8(&reader, &pOutMsg->header.seq) ||
        !s_readU16(&reader, &pOutMsg->header.payloadLen))
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    if (pOutMsg->header.version != VMXDECK_PROTOCOL_VERSION)
    {
        return VMXDECK_STATUS_ERR_VERSION_MISMATCH;
    }

    if (((size_t)pOutMsg->header.payloadLen > VMXDECK_MAX_PAYLOAD_SIZE) ||
        ((VMXDECK_HEADER_SIZE + (size_t)pOutMsg->header.payloadLen) !=
         packetLen))
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    bool bOk = false;

    switch ((vmxDeckMsgType_t)pOutMsg->header.msgType)
    {
        case VMXDECK_MSG_CLIENT_HELLO:
            bOk = s_readU16(&reader, &pOutMsg->body.clientHello.maxFrameSize) &&
                  s_readU16(
                      &reader, &pOutMsg->body.clientHello.requestedPeakPeriodMs
                  ) &&
                  s_readU32(&reader, &pOutMsg->body.clientHello.capabilities);
            break;

        case VMXDECK_MSG_SERVER_HELLO:
            bOk = s_readU16(&reader, &pOutMsg->body.serverHello.maxFrameSize) &&
                  s_readU16(
                      &reader, &pOutMsg->body.serverHello.activePeakPeriodMs
                  ) &&
                  s_readU32(&reader, &pOutMsg->body.serverHello.sessionEpoch) &&
                  s_readU32(&reader, &pOutMsg->body.serverHello.capabilities);
            break;

        case VMXDECK_MSG_PING:
        case VMXDECK_MSG_PONG:
            bOk = s_readU32(&reader, &pOutMsg->body.pingPong.timestampMs);
            break;

        case VMXDECK_MSG_REQUEST_SNAPSHOT:
        case VMXDECK_MSG_SERVER_GOODBYE: bOk = true; break;

        case VMXDECK_MSG_SNAPSHOT_BEGIN:
            bOk =
                s_readU32(&reader, &pOutMsg->body.snapshotBegin.snapshotId) &&
                s_readU16(&reader, &pOutMsg->body.snapshotBegin.deviceCount) &&
                s_readU16(&reader, &pOutMsg->body.snapshotBegin.sessionCount);
            break;

        case VMXDECK_MSG_SNAPSHOT_END:
            bOk = s_readU32(&reader, &pOutMsg->body.snapshotEnd.snapshotId);
            break;

        case VMXDECK_MSG_ACK:
        case VMXDECK_MSG_NACK:
            bOk = s_readU8(&reader, &pOutMsg->body.ack.refSeq) &&
                  s_readU8(&reader, &pOutMsg->body.ack.refMsgType) &&
                  s_readU8(&reader, &pOutMsg->body.ack.status);
            break;

        case VMXDECK_MSG_DEVICE_ADDED:
            bOk = s_decodeDeviceAdded(&reader, &pOutMsg->body.deviceAdded);
            break;

        case VMXDECK_MSG_DEVICE_REMOVED:
            bOk = s_readU16(&reader, &pOutMsg->body.deviceRemoved.deviceHandle);
            break;

        case VMXDECK_MSG_DEVICE_UPDATED:
            bOk = s_decodeDeviceUpdated(&reader, &pOutMsg->body.deviceUpdated);
            break;

        case VMXDECK_MSG_SESSION_ADDED:
            bOk = s_decodeSessionAdded(&reader, &pOutMsg->body.sessionAdded);
            break;

        case VMXDECK_MSG_SESSION_REMOVED:
            bOk =
                s_readU16(&reader, &pOutMsg->body.sessionRemoved.sessionHandle);
            break;

        case VMXDECK_MSG_SESSION_UPDATED:
            bOk =
                s_decodeSessionUpdated(&reader, &pOutMsg->body.sessionUpdated);
            break;

        case VMXDECK_MSG_PEAK_BATCH:
            bOk = s_decodePeakBatch(&reader, &pOutMsg->body.peakBatch);
            break;

        case VMXDECK_MSG_SET_DEVICE_VOLUME:
        case VMXDECK_MSG_SET_SESSION_VOLUME:
            bOk = s_readU16(&reader, &pOutMsg->body.setVolume.handle) &&
                  s_readUq115(&reader, &pOutMsg->body.setVolume.volume);
            break;

        case VMXDECK_MSG_SET_DEVICE_MUTE:
        case VMXDECK_MSG_SET_SESSION_MUTE:
            bOk = s_readU16(&reader, &pOutMsg->body.setMute.handle) &&
                  s_readBoolU8(&reader, &pOutMsg->body.setMute.bIsMuted);
            break;

        case VMXDECK_MSG_SET_PEAK_PERIOD:
            bOk = s_readU16(&reader, &pOutMsg->body.setPeakPeriod.periodMs);
            break;

        default: return VMXDECK_STATUS_ERR_UNKNOWN_MSG;
    }

    if (!bOk || (reader.pos != reader.len))
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    return VMXDECK_STATUS_OK;
}

vmxDeckStatus_t
vmxDeckEncodeMessage
(
    const vmxDeckMessage_t *pMsg,
    uint8_t                *pOutFrame,
    size_t                  outCap,
    size_t                 *pOutLen
)
{
    uint8_t packet[VMXDECK_HEADER_SIZE + VMXDECK_MAX_PAYLOAD_SIZE];
    size_t  packetLen = 0U;

    vmxDeckStatus_t status =
        vmxDeckEncodePacket(pMsg, packet, sizeof(packet), &packetLen);
    if (status != VMXDECK_STATUS_OK)
    {
        return status;
    }

    if (!vmxDeckFrameEncode(packet, packetLen, pOutFrame, outCap, pOutLen))
    {
        return VMXDECK_STATUS_ERR_BAD_PAYLOAD;
    }

    return VMXDECK_STATUS_OK;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_writeU8
(
    vmxDeckWriter_t *pWriter,
    uint8_t          value
)
{
    if ((pWriter->pos + 1U) > pWriter->cap)
    {
        return false;
    }
    pWriter->pBuf[pWriter->pos++] = value;
    return true;
}

static bool
s_writeBoolU8
(
    vmxDeckWriter_t *pWriter,
    uint8_t          value
)
{
    return s_writeU8(pWriter, (value != 0U) ? (uint8_t)1U : (uint8_t)0U);
}

static bool
s_writeU16
(
    vmxDeckWriter_t *pWriter,
    uint16_t         value
)
{
    if ((pWriter->pos + 2U) > pWriter->cap)
    {
        return false;
    }
    pWriter->pBuf[pWriter->pos++] = (uint8_t)(value & 0xFFU);
    pWriter->pBuf[pWriter->pos++] = (uint8_t)(((uint32_t)value >> 8U) & 0xFFU);
    return true;
}

static bool
s_writeU32
(
    vmxDeckWriter_t *pWriter,
    uint32_t         value
)
{
    if ((pWriter->pos + 4U) > pWriter->cap)
    {
        return false;
    }
    pWriter->pBuf[pWriter->pos++] = (uint8_t)(value & 0xFFU);
    pWriter->pBuf[pWriter->pos++] = (uint8_t)((value >> 8U) & 0xFFU);
    pWriter->pBuf[pWriter->pos++] = (uint8_t)((value >> 16U) & 0xFFU);
    pWriter->pBuf[pWriter->pos++] = (uint8_t)((value >> 24U) & 0xFFU);
    return true;
}

static bool
s_writeBytes
(
    vmxDeckWriter_t *pWriter,
    const void      *pSrc,
    size_t           count
)
{
    if (count == 0U)
    {
        return true;
    }
    if ((pSrc == NULL) || ((pWriter->pos + count) > pWriter->cap))
    {
        return false;
    }
    memcpy(&pWriter->pBuf[pWriter->pos], pSrc, count);
    pWriter->pos += count;
    return true;
}

static bool
s_writeName
(
    vmxDeckWriter_t *pWriter,
    const char      *pSrc,
    uint8_t          nameLen
)
{
    if ((size_t)nameLen > VMXDECK_MAX_NAME_LEN)
    {
        return false;
    }
    return s_writeU8(pWriter, nameLen) && s_writeBytes(pWriter, pSrc, nameLen);
}

static bool
s_readU8
(
    vmxDeckReader_t *pReader,
    uint8_t         *pOut
)
{
    if ((pReader->pos + 1U) > pReader->len)
    {
        return false;
    }
    *pOut = pReader->pBuf[pReader->pos++];
    return true;
}

static bool
s_readU16
(
    vmxDeckReader_t *pReader,
    uint16_t        *pOut
)
{
    if ((pReader->pos + 2U) > pReader->len)
    {
        return false;
    }
    uint16_t value =
        (uint16_t)((uint32_t)pReader->pBuf[pReader->pos] |
                   ((uint32_t)pReader->pBuf[pReader->pos + 1U] << 8U));
    pReader->pos += 2U;
    *pOut         = value;
    return true;
}

static bool
s_readU32
(
    vmxDeckReader_t *pReader,
    uint32_t        *pOut
)
{
    if ((pReader->pos + 4U) > pReader->len)
    {
        return false;
    }
    uint32_t value  = (uint32_t)pReader->pBuf[pReader->pos] |
                      ((uint32_t)pReader->pBuf[pReader->pos + 1U] << 8U) |
                      ((uint32_t)pReader->pBuf[pReader->pos + 2U] << 16U) |
                      ((uint32_t)pReader->pBuf[pReader->pos + 3U] << 24U);
    pReader->pos   += 4U;
    *pOut           = value;
    return true;
}

static bool
s_readBoolU8
(
    vmxDeckReader_t *pReader,
    uint8_t         *pOut
)
{
    uint8_t value = 0U;
    if (!s_readU8(pReader, &value) || (value > 1U))
    {
        return false;
    }
    *pOut = value;
    return true;
}

static bool
s_readUq115
(
    vmxDeckReader_t *pReader,
    vmxDeckUq115_t  *pOut
)
{
    uint16_t value = 0U;
    if (!s_readU16(pReader, &value) || (value > VMXDECK_UQ1_15_ONE))
    {
        return false;
    }
    *pOut = value;
    return true;
}

static bool
s_readName
(
    vmxDeckReader_t *pReader,
    char            *pDst,
    uint8_t         *pOutLen
)
{
    uint8_t len = 0U;
    if (!s_readU8(pReader, &len) || ((size_t)len > VMXDECK_MAX_NAME_LEN))
    {
        return false;
    }
    if ((pReader->pos + (size_t)len) > pReader->len)
    {
        return false;
    }
    if (len > 0U)
    {
        memcpy(pDst, &pReader->pBuf[pReader->pos], len);
        pReader->pos += len;
    }
    pDst[len] = '\0';
    *pOutLen  = len;
    return true;
}

static bool
s_isValidDeviceState
(
    uint8_t state
)
{
    return state <= (uint8_t)VMXDECK_DEVICE_STATE_UNPLUGGED;
}

static bool
s_isValidSessionState
(
    uint8_t state
)
{
    return state <= (uint8_t)VMXDECK_SESSION_STATE_EXPIRED;
}

static bool
s_isValidControlCapability
(
    uint8_t capability
)
{
    return capability <= (uint8_t)VMXDECK_CONTROL_FULL;
}

static bool
s_encodeDeviceAdded
(
    vmxDeckWriter_t            *pWriter,
    const vmxDeckDeviceAdded_t *pDev
)
{
    if (!s_isValidDeviceState(pDev->state) ||
        (pDev->volume > VMXDECK_UQ1_15_ONE))
    {
        return false;
    }
    return s_writeU16(pWriter, pDev->deviceHandle) &&
           s_writeU8(pWriter, pDev->state) &&
           s_writeBoolU8(pWriter, pDev->bIsDefault) &&
           s_writeU16(pWriter, pDev->volume) &&
           s_writeBoolU8(pWriter, pDev->bIsMuted) &&
           s_writeName(pWriter, pDev->name, pDev->nameLen);
}

static bool
s_encodeDeviceUpdated
(
    vmxDeckWriter_t              *pWriter,
    const vmxDeckDeviceUpdated_t *pDev
)
{
    if ((pDev->fieldMask == 0U) ||
        ((pDev->fieldMask & (uint8_t)(~VMXDECK_DEV_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }

    bool bOk = s_writeU16(pWriter, pDev->deviceHandle) &&
               s_writeU8(pWriter, pDev->fieldMask);
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_NAME) != 0U))
    {
        bOk = s_writeName(pWriter, pDev->name, pDev->nameLen);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_STATE) != 0U))
    {
        bOk = s_isValidDeviceState(pDev->state) &&
              s_writeU8(pWriter, pDev->state);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_DEFAULT) != 0U))
    {
        bOk = s_writeBoolU8(pWriter, pDev->bIsDefault);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_VOLUME) != 0U))
    {
        bOk = (pDev->volume <= VMXDECK_UQ1_15_ONE) &&
              s_writeU16(pWriter, pDev->volume);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_MUTE) != 0U))
    {
        bOk = s_writeBoolU8(pWriter, pDev->bIsMuted);
    }
    return bOk;
}

static bool
s_encodeSessionAdded
(
    vmxDeckWriter_t             *pWriter,
    const vmxDeckSessionAdded_t *pSess
)
{
    if (!s_isValidSessionState(pSess->state) ||
        !s_isValidControlCapability(pSess->controlCapability) ||
        (pSess->volume > VMXDECK_UQ1_15_ONE))
    {
        return false;
    }
    return s_writeU16(pWriter, pSess->sessionHandle) &&
           s_writeU16(pWriter, pSess->deviceHandle) &&
           s_writeU32(pWriter, pSess->processId) &&
           s_writeU8(pWriter, pSess->state) &&
           s_writeU8(pWriter, pSess->controlCapability) &&
           s_writeBoolU8(pWriter, pSess->bIsSystemSounds) &&
           s_writeU16(pWriter, pSess->volume) &&
           s_writeBoolU8(pWriter, pSess->bIsMuted) &&
           s_writeName(pWriter, pSess->name, pSess->nameLen);
}

static bool
s_encodeSessionUpdated
(
    vmxDeckWriter_t               *pWriter,
    const vmxDeckSessionUpdated_t *pSess
)
{
    if ((pSess->fieldMask == 0U) ||
        ((pSess->fieldMask & (uint8_t)(~VMXDECK_SESS_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }

    bool bOk = s_writeU16(pWriter, pSess->sessionHandle) &&
               s_writeU8(pWriter, pSess->fieldMask);
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_NAME) != 0U))
    {
        bOk = s_writeName(pWriter, pSess->name, pSess->nameLen);
    }
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_STATE) != 0U))
    {
        bOk = s_isValidSessionState(pSess->state) &&
              s_writeU8(pWriter, pSess->state);
    }
    if (bOk &&
        ((pSess->fieldMask & VMXDECK_SESS_FIELD_CONTROL_CAPABILITY) != 0U))
    {
        bOk = s_isValidControlCapability(pSess->controlCapability) &&
              s_writeU8(pWriter, pSess->controlCapability);
    }
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_VOLUME) != 0U))
    {
        bOk = (pSess->volume <= VMXDECK_UQ1_15_ONE) &&
              s_writeU16(pWriter, pSess->volume);
    }
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_MUTE) != 0U))
    {
        bOk = s_writeBoolU8(pWriter, pSess->bIsMuted);
    }
    return bOk;
}

static bool
s_encodePeakBatch
(
    vmxDeckWriter_t          *pWriter,
    const vmxDeckPeakBatch_t *pBatch
)
{
    if ((size_t)pBatch->count > VMXDECK_MAX_PEAK_BATCH_ENTRIES)
    {
        return false;
    }

    bool bOk = s_writeU8(pWriter, pBatch->count);
    for (uint8_t i = 0U; bOk && (i < pBatch->count); ++i)
    {
        const vmxDeckPeakEntry_t *pEntry = &pBatch->entries[i];
        if ((pEntry->kind > (uint8_t)VMXDECK_PEAK_TARGET_SESSION) ||
            (pEntry->peak > VMXDECK_UQ1_15_ONE))
        {
            return false;
        }
        bOk = s_writeU8(pWriter, pEntry->kind) &&
              s_writeU16(pWriter, pEntry->handle) &&
              s_writeU16(pWriter, pEntry->peak);
    }
    return bOk;
}

static bool
s_decodeDeviceAdded
(
    vmxDeckReader_t      *pReader,
    vmxDeckDeviceAdded_t *pDev
)
{
    return s_readU16(pReader, &pDev->deviceHandle) &&
           s_readU8(pReader, &pDev->state) &&
           s_isValidDeviceState(pDev->state) &&
           s_readBoolU8(pReader, &pDev->bIsDefault) &&
           s_readUq115(pReader, &pDev->volume) &&
           s_readBoolU8(pReader, &pDev->bIsMuted) &&
           s_readName(pReader, pDev->name, &pDev->nameLen);
}

static bool
s_decodeDeviceUpdated
(
    vmxDeckReader_t        *pReader,
    vmxDeckDeviceUpdated_t *pDev
)
{
    bool bOk = s_readU16(pReader, &pDev->deviceHandle) &&
               s_readU8(pReader, &pDev->fieldMask);
    if (!bOk || (pDev->fieldMask == 0U) ||
        ((pDev->fieldMask & (uint8_t)(~VMXDECK_DEV_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_NAME) != 0U))
    {
        bOk = s_readName(pReader, pDev->name, &pDev->nameLen);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_STATE) != 0U))
    {
        bOk = s_readU8(pReader, &pDev->state) &&
              s_isValidDeviceState(pDev->state);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_DEFAULT) != 0U))
    {
        bOk = s_readBoolU8(pReader, &pDev->bIsDefault);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_VOLUME) != 0U))
    {
        bOk = s_readUq115(pReader, &pDev->volume);
    }
    if (bOk && ((pDev->fieldMask & VMXDECK_DEV_FIELD_MUTE) != 0U))
    {
        bOk = s_readBoolU8(pReader, &pDev->bIsMuted);
    }
    return bOk;
}

static bool
s_decodeSessionAdded
(
    vmxDeckReader_t       *pReader,
    vmxDeckSessionAdded_t *pSess
)
{
    return s_readU16(pReader, &pSess->sessionHandle) &&
           s_readU16(pReader, &pSess->deviceHandle) &&
           s_readU32(pReader, &pSess->processId) &&
           s_readU8(pReader, &pSess->state) &&
           s_isValidSessionState(pSess->state) &&
           s_readU8(pReader, &pSess->controlCapability) &&
           s_isValidControlCapability(pSess->controlCapability) &&
           s_readBoolU8(pReader, &pSess->bIsSystemSounds) &&
           s_readUq115(pReader, &pSess->volume) &&
           s_readBoolU8(pReader, &pSess->bIsMuted) &&
           s_readName(pReader, pSess->name, &pSess->nameLen);
}

static bool
s_decodeSessionUpdated
(
    vmxDeckReader_t         *pReader,
    vmxDeckSessionUpdated_t *pSess
)
{
    bool bOk = s_readU16(pReader, &pSess->sessionHandle) &&
               s_readU8(pReader, &pSess->fieldMask);
    if (!bOk || (pSess->fieldMask == 0U) ||
        ((pSess->fieldMask & (uint8_t)(~VMXDECK_SESS_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_NAME) != 0U))
    {
        bOk = s_readName(pReader, pSess->name, &pSess->nameLen);
    }
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_STATE) != 0U))
    {
        bOk = s_readU8(pReader, &pSess->state) &&
              s_isValidSessionState(pSess->state);
    }
    if (bOk &&
        ((pSess->fieldMask & VMXDECK_SESS_FIELD_CONTROL_CAPABILITY) != 0U))
    {
        bOk = s_readU8(pReader, &pSess->controlCapability) &&
              s_isValidControlCapability(pSess->controlCapability);
    }
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_VOLUME) != 0U))
    {
        bOk = s_readUq115(pReader, &pSess->volume);
    }
    if (bOk && ((pSess->fieldMask & VMXDECK_SESS_FIELD_MUTE) != 0U))
    {
        bOk = s_readBoolU8(pReader, &pSess->bIsMuted);
    }
    return bOk;
}

static bool
s_decodePeakBatch
(
    vmxDeckReader_t    *pReader,
    vmxDeckPeakBatch_t *pBatch
)
{
    bool bOk = s_readU8(pReader, &pBatch->count) &&
               ((size_t)pBatch->count <= VMXDECK_MAX_PEAK_BATCH_ENTRIES);
    for (uint8_t i = 0U; bOk && (i < pBatch->count); ++i)
    {
        vmxDeckPeakEntry_t *pEntry = &pBatch->entries[i];
        bOk = s_readU8(pReader, &pEntry->kind) &&
              (pEntry->kind <= (uint8_t)VMXDECK_PEAK_TARGET_SESSION) &&
              s_readU16(pReader, &pEntry->handle) &&
              s_readUq115(pReader, &pEntry->peak);
    }
    return bOk;
}
