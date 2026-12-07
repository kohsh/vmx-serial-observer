/**
 * @file codec.c
 * @brief Little-endian packet serialization, validation, and deserialization
 *        for `vsoMessage_t`.
 */

/* ==== Application Includes ================================================ */

#include <vso/wire_protocol/codec.h>

/* ==== Library Includes ==================================================== */

#include <vso/wire_protocol/frame.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Internal Types ====================================================== */

/** @brief Bounds-checked cursor for little-endian packet serialization. */
typedef struct vsoWriter
{
    uint8_t *pBuf;
    size_t   cap;
    size_t   pos;
} vsoWriter_t;

/** @brief Bounds-checked cursor for little-endian packet deserialization. */
typedef struct vsoReader
{
    const uint8_t *pBuf;
    size_t         len;
    size_t         pos;
} vsoReader_t;

/* ==== Forward Declarations ================================================ */

static bool s_writeU8(vsoWriter_t *pWriter, uint8_t value);
static bool s_writeBoolU8(vsoWriter_t *pWriter, uint8_t value);
static bool s_writeU16(vsoWriter_t *pWriter, uint16_t value);
static bool s_writeU32(vsoWriter_t *pWriter, uint32_t value);
static bool s_writeBytes(vsoWriter_t *pWriter, const void *pSrc, size_t count);
static bool s_writeName(vsoWriter_t *pWriter, const char *pSrc,
                        uint8_t nameLen);

static bool s_readU8(vsoReader_t *pReader, uint8_t *pOut);
static bool s_readU16(vsoReader_t *pReader, uint16_t *pOut);
static bool s_readU32(vsoReader_t *pReader, uint32_t *pOut);
static bool s_readBoolU8(vsoReader_t *pReader, uint8_t *pOut);
static bool s_readUq115(vsoReader_t *pReader, vsoUq115_t *pOut);
static bool s_readName(vsoReader_t *pReader, char *pDst, uint8_t *pOutLen);

static bool s_isValidDeviceState(uint8_t state);
static bool s_isValidSessionState(uint8_t state);
static bool s_isValidControlCapability(uint8_t capability);

static bool s_encodeDeviceAdded(vsoWriter_t            *pWriter,
                                const vsoDeviceAdded_t *pDev);
static bool s_encodeDeviceUpdated(vsoWriter_t              *pWriter,
                                  const vsoDeviceUpdated_t *pDev);
static bool s_encodeSessionAdded(vsoWriter_t             *pWriter,
                                 const vsoSessionAdded_t *pSess);
static bool s_encodeSessionUpdated(vsoWriter_t               *pWriter,
                                   const vsoSessionUpdated_t *pSess);
static bool s_encodePeakBatch(vsoWriter_t          *pWriter,
                              const vsoPeakBatch_t *pBatch);

static bool s_decodeDeviceAdded(vsoReader_t *pReader, vsoDeviceAdded_t *pDev);
static bool s_decodeDeviceUpdated(vsoReader_t        *pReader,
                                  vsoDeviceUpdated_t *pDev);
static bool s_decodeSessionAdded(vsoReader_t       *pReader,
                                 vsoSessionAdded_t *pSess);
static bool s_decodeSessionUpdated(vsoReader_t         *pReader,
                                   vsoSessionUpdated_t *pSess);
static bool s_decodePeakBatch(vsoReader_t *pReader, vsoPeakBatch_t *pBatch);

/* ==== Public Function Implementations ===================================== */

void vsoCopyName(char *pDst, uint8_t *pOutLen, const char *pSrc, size_t srcLen)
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

    size_t copyLen = (srcLen > VSO_MAX_NAME_LEN) ? VSO_MAX_NAME_LEN : srcLen;

    /* Avoid cutting in the middle of a multi-byte UTF-8 character. */
    if (srcLen > VSO_MAX_NAME_LEN)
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

vsoStatus_t vsoEncodePacket(const vsoMessage_t *pMsg, uint8_t *pOutBuf,
                            size_t outCap, size_t *pOutLen)
{
    if ((pMsg == NULL) || (pOutBuf == NULL) || (pOutLen == NULL))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    if (outCap < VSO_HEADER_SIZE)
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    size_t      maxLen = VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE;
    vsoWriter_t writer = {
        .pBuf = pOutBuf,
        .cap  = (outCap < maxLen) ? outCap : maxLen,
        .pos  = VSO_HEADER_SIZE,
    };

    bool bOk = false;

    switch ((vsoMsgType_t)pMsg->header.msgType)
    {
        case VSO_MSG_CLIENT_HELLO:
            bOk = s_writeU16(&writer, pMsg->body.clientHello.maxFrameSize) &&
                  s_writeU16(&writer,
                             pMsg->body.clientHello.requestedPeakPeriodMs) &&
                  s_writeU32(&writer, pMsg->body.clientHello.capabilities);
            break;

        case VSO_MSG_SERVER_HELLO:
            bOk = s_writeU16(&writer, pMsg->body.serverHello.maxFrameSize) &&
                  s_writeU16(&writer,
                             pMsg->body.serverHello.activePeakPeriodMs) &&
                  s_writeU32(&writer, pMsg->body.serverHello.sessionEpoch) &&
                  s_writeU32(&writer, pMsg->body.serverHello.capabilities);
            break;

        case VSO_MSG_PING:
        case VSO_MSG_PONG:
            bOk = s_writeU32(&writer, pMsg->body.pingPong.timestampMs);
            break;

        case VSO_MSG_REQUEST_SNAPSHOT:
        case VSO_MSG_SERVER_GOODBYE: bOk = true; break;

        case VSO_MSG_SNAPSHOT_BEGIN:
            bOk = s_writeU32(&writer, pMsg->body.snapshotBegin.snapshotId) &&
                  s_writeU16(&writer, pMsg->body.snapshotBegin.deviceCount) &&
                  s_writeU16(&writer, pMsg->body.snapshotBegin.sessionCount);
            break;

        case VSO_MSG_SNAPSHOT_END:
            bOk = s_writeU32(&writer, pMsg->body.snapshotEnd.snapshotId);
            break;

        case VSO_MSG_ACK:
        case VSO_MSG_NACK:
            bOk = s_writeU8(&writer, pMsg->body.ack.refSeq) &&
                  s_writeU8(&writer, pMsg->body.ack.refMsgType) &&
                  s_writeU8(&writer, pMsg->body.ack.status);
            break;

        case VSO_MSG_DEVICE_ADDED:
            bOk = s_encodeDeviceAdded(&writer, &pMsg->body.deviceAdded);
            break;

        case VSO_MSG_DEVICE_REMOVED:
            bOk = s_writeU16(&writer, pMsg->body.deviceRemoved.deviceHandle);
            break;

        case VSO_MSG_DEVICE_UPDATED:
            bOk = s_encodeDeviceUpdated(&writer, &pMsg->body.deviceUpdated);
            break;

        case VSO_MSG_SESSION_ADDED:
            bOk = s_encodeSessionAdded(&writer, &pMsg->body.sessionAdded);
            break;

        case VSO_MSG_SESSION_REMOVED:
            bOk = s_writeU16(&writer, pMsg->body.sessionRemoved.sessionHandle);
            break;

        case VSO_MSG_SESSION_UPDATED:
            bOk = s_encodeSessionUpdated(&writer, &pMsg->body.sessionUpdated);
            break;

        case VSO_MSG_PEAK_BATCH:
            bOk = s_encodePeakBatch(&writer, &pMsg->body.peakBatch);
            break;

        case VSO_MSG_SET_DEVICE_VOLUME:
        case VSO_MSG_SET_SESSION_VOLUME:
            if (pMsg->body.setVolume.volume > VSO_UQ1_15_ONE)
            {
                return VSO_STATUS_ERR_BAD_PAYLOAD;
            }
            bOk = s_writeU16(&writer, pMsg->body.setVolume.handle) &&
                  s_writeU16(&writer, pMsg->body.setVolume.volume);
            break;

        case VSO_MSG_SET_DEVICE_MUTE:
        case VSO_MSG_SET_SESSION_MUTE:
            bOk = s_writeU16(&writer, pMsg->body.setMute.handle) &&
                  s_writeBoolU8(&writer, pMsg->body.setMute.bIsMuted);
            break;

        case VSO_MSG_SET_PEAK_PERIOD:
            bOk = s_writeU16(&writer, pMsg->body.setPeakPeriod.periodMs);
            break;

        default: return VSO_STATUS_ERR_UNKNOWN_MSG;
    }

    if (!bOk)
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    size_t  payloadLen = writer.pos - VSO_HEADER_SIZE;
    uint8_t version    = (pMsg->header.version != 0U) ? pMsg->header.version
                                                      : VSO_PROTOCOL_VERSION;

    pOutBuf[0] = version;
    pOutBuf[1] = pMsg->header.msgType;
    pOutBuf[2] = pMsg->header.flags;
    pOutBuf[3] = pMsg->header.seq;
    pOutBuf[4] = (uint8_t)(payloadLen & 0xFFU);
    pOutBuf[5] = (uint8_t)((payloadLen >> 8U) & 0xFFU);

    *pOutLen = writer.pos;
    return VSO_STATUS_OK;
}

vsoStatus_t vsoDecodePacket(const uint8_t *pPacket, size_t packetLen,
                            vsoMessage_t *pOutMsg)
{
    if ((pPacket == NULL) || (pOutMsg == NULL) || (packetLen < VSO_HEADER_SIZE))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    memset(pOutMsg, 0, sizeof(*pOutMsg));

    vsoReader_t reader = {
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
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    if (pOutMsg->header.version != VSO_PROTOCOL_VERSION)
    {
        return VSO_STATUS_ERR_VERSION_MISMATCH;
    }

    if (((size_t)pOutMsg->header.payloadLen > VSO_MAX_PAYLOAD_SIZE) ||
        ((VSO_HEADER_SIZE + (size_t)pOutMsg->header.payloadLen) != packetLen))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    bool bOk = false;

    switch ((vsoMsgType_t)pOutMsg->header.msgType)
    {
        case VSO_MSG_CLIENT_HELLO:
            bOk = s_readU16(&reader, &pOutMsg->body.clientHello.maxFrameSize) &&
                  s_readU16(&reader,
                            &pOutMsg->body.clientHello.requestedPeakPeriodMs) &&
                  s_readU32(&reader, &pOutMsg->body.clientHello.capabilities);
            break;

        case VSO_MSG_SERVER_HELLO:
            bOk = s_readU16(&reader, &pOutMsg->body.serverHello.maxFrameSize) &&
                  s_readU16(&reader,
                            &pOutMsg->body.serverHello.activePeakPeriodMs) &&
                  s_readU32(&reader, &pOutMsg->body.serverHello.sessionEpoch) &&
                  s_readU32(&reader, &pOutMsg->body.serverHello.capabilities);
            break;

        case VSO_MSG_PING:
        case VSO_MSG_PONG:
            bOk = s_readU32(&reader, &pOutMsg->body.pingPong.timestampMs);
            break;

        case VSO_MSG_REQUEST_SNAPSHOT:
        case VSO_MSG_SERVER_GOODBYE: bOk = true; break;

        case VSO_MSG_SNAPSHOT_BEGIN:
            bOk =
                s_readU32(&reader, &pOutMsg->body.snapshotBegin.snapshotId) &&
                s_readU16(&reader, &pOutMsg->body.snapshotBegin.deviceCount) &&
                s_readU16(&reader, &pOutMsg->body.snapshotBegin.sessionCount);
            break;

        case VSO_MSG_SNAPSHOT_END:
            bOk = s_readU32(&reader, &pOutMsg->body.snapshotEnd.snapshotId);
            break;

        case VSO_MSG_ACK:
        case VSO_MSG_NACK:
            bOk = s_readU8(&reader, &pOutMsg->body.ack.refSeq) &&
                  s_readU8(&reader, &pOutMsg->body.ack.refMsgType) &&
                  s_readU8(&reader, &pOutMsg->body.ack.status);
            break;

        case VSO_MSG_DEVICE_ADDED:
            bOk = s_decodeDeviceAdded(&reader, &pOutMsg->body.deviceAdded);
            break;

        case VSO_MSG_DEVICE_REMOVED:
            bOk = s_readU16(&reader, &pOutMsg->body.deviceRemoved.deviceHandle);
            break;

        case VSO_MSG_DEVICE_UPDATED:
            bOk = s_decodeDeviceUpdated(&reader, &pOutMsg->body.deviceUpdated);
            break;

        case VSO_MSG_SESSION_ADDED:
            bOk = s_decodeSessionAdded(&reader, &pOutMsg->body.sessionAdded);
            break;

        case VSO_MSG_SESSION_REMOVED:
            bOk =
                s_readU16(&reader, &pOutMsg->body.sessionRemoved.sessionHandle);
            break;

        case VSO_MSG_SESSION_UPDATED:
            bOk =
                s_decodeSessionUpdated(&reader, &pOutMsg->body.sessionUpdated);
            break;

        case VSO_MSG_PEAK_BATCH:
            bOk = s_decodePeakBatch(&reader, &pOutMsg->body.peakBatch);
            break;

        case VSO_MSG_SET_DEVICE_VOLUME:
        case VSO_MSG_SET_SESSION_VOLUME:
            bOk = s_readU16(&reader, &pOutMsg->body.setVolume.handle) &&
                  s_readUq115(&reader, &pOutMsg->body.setVolume.volume);
            break;

        case VSO_MSG_SET_DEVICE_MUTE:
        case VSO_MSG_SET_SESSION_MUTE:
            bOk = s_readU16(&reader, &pOutMsg->body.setMute.handle) &&
                  s_readBoolU8(&reader, &pOutMsg->body.setMute.bIsMuted);
            break;

        case VSO_MSG_SET_PEAK_PERIOD:
            bOk = s_readU16(&reader, &pOutMsg->body.setPeakPeriod.periodMs);
            break;

        default: return VSO_STATUS_ERR_UNKNOWN_MSG;
    }

    if (!bOk || (reader.pos != reader.len))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    return VSO_STATUS_OK;
}

vsoStatus_t vsoEncodeMessage(const vsoMessage_t *pMsg, uint8_t *pOutFrame,
                             size_t outCap, size_t *pOutLen)
{
    uint8_t packet[VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE];
    size_t  packetLen = 0U;

    vsoStatus_t status =
        vsoEncodePacket(pMsg, packet, sizeof(packet), &packetLen);
    if (status != VSO_STATUS_OK)
    {
        return status;
    }

    if (!vsoFrameEncode(packet, packetLen, pOutFrame, outCap, pOutLen))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    return VSO_STATUS_OK;
}

/* ==== Static Function Implementations ===================================== */

static bool s_writeU8(vsoWriter_t *pWriter, uint8_t value)
{
    if ((pWriter->pos + 1U) > pWriter->cap)
    {
        return false;
    }
    pWriter->pBuf[pWriter->pos++] = value;
    return true;
}

static bool s_writeBoolU8(vsoWriter_t *pWriter, uint8_t value)
{
    return s_writeU8(pWriter, (value != 0U) ? (uint8_t)1U : (uint8_t)0U);
}

static bool s_writeU16(vsoWriter_t *pWriter, uint16_t value)
{
    if ((pWriter->pos + 2U) > pWriter->cap)
    {
        return false;
    }
    pWriter->pBuf[pWriter->pos++] = (uint8_t)(value & 0xFFU);
    pWriter->pBuf[pWriter->pos++] = (uint8_t)(((uint32_t)value >> 8U) & 0xFFU);
    return true;
}

static bool s_writeU32(vsoWriter_t *pWriter, uint32_t value)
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

static bool s_writeBytes(vsoWriter_t *pWriter, const void *pSrc, size_t count)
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

static bool s_writeName(vsoWriter_t *pWriter, const char *pSrc, uint8_t nameLen)
{
    if ((size_t)nameLen > VSO_MAX_NAME_LEN)
    {
        return false;
    }
    return s_writeU8(pWriter, nameLen) && s_writeBytes(pWriter, pSrc, nameLen);
}

static bool s_readU8(vsoReader_t *pReader, uint8_t *pOut)
{
    if ((pReader->pos + 1U) > pReader->len)
    {
        return false;
    }
    *pOut = pReader->pBuf[pReader->pos++];
    return true;
}

static bool s_readU16(vsoReader_t *pReader, uint16_t *pOut)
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

static bool s_readU32(vsoReader_t *pReader, uint32_t *pOut)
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

static bool s_readBoolU8(vsoReader_t *pReader, uint8_t *pOut)
{
    uint8_t value = 0U;
    if (!s_readU8(pReader, &value) || (value > 1U))
    {
        return false;
    }
    *pOut = value;
    return true;
}

static bool s_readUq115(vsoReader_t *pReader, vsoUq115_t *pOut)
{
    uint16_t value = 0U;
    if (!s_readU16(pReader, &value) || (value > VSO_UQ1_15_ONE))
    {
        return false;
    }
    *pOut = value;
    return true;
}

static bool s_readName(vsoReader_t *pReader, char *pDst, uint8_t *pOutLen)
{
    uint8_t len = 0U;
    if (!s_readU8(pReader, &len) || ((size_t)len > VSO_MAX_NAME_LEN))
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

static bool s_isValidDeviceState(uint8_t state)
{
    return state <= (uint8_t)VSO_DEVICE_STATE_UNPLUGGED;
}

static bool s_isValidSessionState(uint8_t state)
{
    return state <= (uint8_t)VSO_SESSION_STATE_EXPIRED;
}

static bool s_isValidControlCapability(uint8_t capability)
{
    return capability <= (uint8_t)VSO_CONTROL_FULL;
}

static bool s_encodeDeviceAdded(vsoWriter_t            *pWriter,
                                const vsoDeviceAdded_t *pDev)
{
    if (!s_isValidDeviceState(pDev->state) || (pDev->volume > VSO_UQ1_15_ONE))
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

static bool s_encodeDeviceUpdated(vsoWriter_t              *pWriter,
                                  const vsoDeviceUpdated_t *pDev)
{
    if ((pDev->fieldMask == 0U) ||
        ((pDev->fieldMask & (uint8_t)(~VSO_DEV_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }

    bool bOk = s_writeU16(pWriter, pDev->deviceHandle) &&
               s_writeU8(pWriter, pDev->fieldMask);
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_NAME) != 0U))
    {
        bOk = s_writeName(pWriter, pDev->name, pDev->nameLen);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_STATE) != 0U))
    {
        bOk = s_isValidDeviceState(pDev->state) &&
              s_writeU8(pWriter, pDev->state);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_DEFAULT) != 0U))
    {
        bOk = s_writeBoolU8(pWriter, pDev->bIsDefault);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_VOLUME) != 0U))
    {
        bOk = (pDev->volume <= VSO_UQ1_15_ONE) &&
              s_writeU16(pWriter, pDev->volume);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_MUTE) != 0U))
    {
        bOk = s_writeBoolU8(pWriter, pDev->bIsMuted);
    }
    return bOk;
}

static bool s_encodeSessionAdded(vsoWriter_t             *pWriter,
                                 const vsoSessionAdded_t *pSess)
{
    if (!s_isValidSessionState(pSess->state) ||
        !s_isValidControlCapability(pSess->controlCapability) ||
        (pSess->volume > VSO_UQ1_15_ONE))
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

static bool s_encodeSessionUpdated(vsoWriter_t               *pWriter,
                                   const vsoSessionUpdated_t *pSess)
{
    if ((pSess->fieldMask == 0U) ||
        ((pSess->fieldMask & (uint8_t)(~VSO_SESS_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }

    bool bOk = s_writeU16(pWriter, pSess->sessionHandle) &&
               s_writeU8(pWriter, pSess->fieldMask);
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_NAME) != 0U))
    {
        bOk = s_writeName(pWriter, pSess->name, pSess->nameLen);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_STATE) != 0U))
    {
        bOk = s_isValidSessionState(pSess->state) &&
              s_writeU8(pWriter, pSess->state);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_CONTROL_CAPABILITY) != 0U))
    {
        bOk = s_isValidControlCapability(pSess->controlCapability) &&
              s_writeU8(pWriter, pSess->controlCapability);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_VOLUME) != 0U))
    {
        bOk = (pSess->volume <= VSO_UQ1_15_ONE) &&
              s_writeU16(pWriter, pSess->volume);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_MUTE) != 0U))
    {
        bOk = s_writeBoolU8(pWriter, pSess->bIsMuted);
    }
    return bOk;
}

static bool s_encodePeakBatch(vsoWriter_t          *pWriter,
                              const vsoPeakBatch_t *pBatch)
{
    if ((size_t)pBatch->count > VSO_MAX_PEAK_BATCH_ENTRIES)
    {
        return false;
    }

    bool bOk = s_writeU8(pWriter, pBatch->count);
    for (uint8_t i = 0U; bOk && (i < pBatch->count); ++i)
    {
        const vsoPeakEntry_t *pEntry = &pBatch->entries[i];
        if ((pEntry->kind > (uint8_t)VSO_PEAK_TARGET_SESSION) ||
            (pEntry->peak > VSO_UQ1_15_ONE))
        {
            return false;
        }
        bOk = s_writeU8(pWriter, pEntry->kind) &&
              s_writeU16(pWriter, pEntry->handle) &&
              s_writeU16(pWriter, pEntry->peak);
    }
    return bOk;
}

static bool s_decodeDeviceAdded(vsoReader_t *pReader, vsoDeviceAdded_t *pDev)
{
    return s_readU16(pReader, &pDev->deviceHandle) &&
           s_readU8(pReader, &pDev->state) &&
           s_isValidDeviceState(pDev->state) &&
           s_readBoolU8(pReader, &pDev->bIsDefault) &&
           s_readUq115(pReader, &pDev->volume) &&
           s_readBoolU8(pReader, &pDev->bIsMuted) &&
           s_readName(pReader, pDev->name, &pDev->nameLen);
}

static bool s_decodeDeviceUpdated(vsoReader_t        *pReader,
                                  vsoDeviceUpdated_t *pDev)
{
    bool bOk = s_readU16(pReader, &pDev->deviceHandle) &&
               s_readU8(pReader, &pDev->fieldMask);
    if (!bOk || (pDev->fieldMask == 0U) ||
        ((pDev->fieldMask & (uint8_t)(~VSO_DEV_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_NAME) != 0U))
    {
        bOk = s_readName(pReader, pDev->name, &pDev->nameLen);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_STATE) != 0U))
    {
        bOk = s_readU8(pReader, &pDev->state) &&
              s_isValidDeviceState(pDev->state);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_DEFAULT) != 0U))
    {
        bOk = s_readBoolU8(pReader, &pDev->bIsDefault);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_VOLUME) != 0U))
    {
        bOk = s_readUq115(pReader, &pDev->volume);
    }
    if (bOk && ((pDev->fieldMask & VSO_DEV_FIELD_MUTE) != 0U))
    {
        bOk = s_readBoolU8(pReader, &pDev->bIsMuted);
    }
    return bOk;
}

static bool s_decodeSessionAdded(vsoReader_t *pReader, vsoSessionAdded_t *pSess)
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

static bool s_decodeSessionUpdated(vsoReader_t         *pReader,
                                   vsoSessionUpdated_t *pSess)
{
    bool bOk = s_readU16(pReader, &pSess->sessionHandle) &&
               s_readU8(pReader, &pSess->fieldMask);
    if (!bOk || (pSess->fieldMask == 0U) ||
        ((pSess->fieldMask & (uint8_t)(~VSO_SESS_FIELD_ALL_VALID)) != 0U))
    {
        return false;
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_NAME) != 0U))
    {
        bOk = s_readName(pReader, pSess->name, &pSess->nameLen);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_STATE) != 0U))
    {
        bOk = s_readU8(pReader, &pSess->state) &&
              s_isValidSessionState(pSess->state);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_CONTROL_CAPABILITY) != 0U))
    {
        bOk = s_readU8(pReader, &pSess->controlCapability) &&
              s_isValidControlCapability(pSess->controlCapability);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_VOLUME) != 0U))
    {
        bOk = s_readUq115(pReader, &pSess->volume);
    }
    if (bOk && ((pSess->fieldMask & VSO_SESS_FIELD_MUTE) != 0U))
    {
        bOk = s_readBoolU8(pReader, &pSess->bIsMuted);
    }
    return bOk;
}

static bool s_decodePeakBatch(vsoReader_t *pReader, vsoPeakBatch_t *pBatch)
{
    bool bOk = s_readU8(pReader, &pBatch->count) &&
               ((size_t)pBatch->count <= VSO_MAX_PEAK_BATCH_ENTRIES);
    for (uint8_t i = 0U; bOk && (i < pBatch->count); ++i)
    {
        vsoPeakEntry_t *pEntry = &pBatch->entries[i];
        bOk = s_readU8(pReader, &pEntry->kind) &&
              (pEntry->kind <= (uint8_t)VSO_PEAK_TARGET_SESSION) &&
              s_readU16(pReader, &pEntry->handle) &&
              s_readUq115(pReader, &pEntry->peak);
    }
    return bOk;
}
