/**
 * @file frame.c
 * @brief Wire frame encoder and streaming COBS + CRC-16 frame decoder
 *        implementation.
 */

/* ==== Application Includes ================================================ */

#include <vso/wire_protocol/frame.h>

/* ==== Library Includes ==================================================== */

#include <vso/wire_protocol/cobs.h>
#include <vso/wire_protocol/crc16.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Forward Declarations ================================================ */

static void s_processBuffer(
    vsoFrameDecoder_t *pDecoder,
    vsoFrameCallback_t pCallback,
    void              *pUserData
);

/* ==== Public Function Implementations ===================================== */

bool
vsoFrameEncode
(
    const uint8_t *pPacket,
    size_t         packetLen,
    uint8_t       *pOutBuf,
    size_t         outCap,
    size_t        *pOutLen
)
{
    if ((pPacket == NULL) || (pOutBuf == NULL) || (pOutLen == NULL))
    {
        return false;
    }

    if ((packetLen < VSO_HEADER_SIZE) ||
        (packetLen > (VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE)))
    {
        return false;
    }

    uint8_t raw[VSO_MAX_RAW_PACKET_SIZE];
    memcpy(raw, pPacket, packetLen);

    uint16_t crc        = vsoCrc16(raw, packetLen);
    raw[packetLen]      = (uint8_t)(crc & 0xFFU);
    raw[packetLen + 1U] = (uint8_t)(((uint32_t)crc >> 8U) & 0xFFU);

    if (outCap < 2U)
    {
        return false;
    }

    size_t encodedLen = 0U;
    if (!vsoCobsEncode(
            raw, packetLen + VSO_CRC_SIZE, pOutBuf, outCap - 1U, &encodedLen
        ))
    {
        return false;
    }

    pOutBuf[encodedLen] = VSO_FRAME_DELIMITER;
    *pOutLen            = encodedLen + 1U;
    return true;
}

void
vsoFrameDecoderInit
(
    vsoFrameDecoder_t *pDecoder
)
{
    if (pDecoder == NULL)
    {
        return;
    }

    memset(pDecoder, 0, sizeof(*pDecoder));
}

void
vsoFrameDecoderReset
(
    vsoFrameDecoder_t *pDecoder
)
{
    if (pDecoder == NULL)
    {
        return;
    }

    pDecoder->len       = 0U;
    pDecoder->bOverflow = false;
}

void
vsoFrameDecoderFeed
(
    vsoFrameDecoder_t *pDecoder,
    const uint8_t     *pData,
    size_t             dataLen,
    vsoFrameCallback_t pCallback,
    void              *pUserData
)
{
    if ((pDecoder == NULL) || (pData == NULL) || (dataLen == 0U))
    {
        return;
    }

    const size_t maxCobsBytes =
        VSO_COBS_MAX_ENCODED_SIZE(VSO_MAX_RAW_PACKET_SIZE);

    for (size_t i = 0U; i < dataLen; ++i)
    {
        uint8_t byte = pData[i];

        if (byte == VSO_FRAME_DELIMITER)
        {
            if (pDecoder->bOverflow)
            {
                pDecoder->bOverflow = false;
                pDecoder->len       = 0U;
            }
            else if (pDecoder->len > 0U)
            {
                s_processBuffer(pDecoder, pCallback, pUserData);
                pDecoder->len = 0U;
            }
        }
        else if (!pDecoder->bOverflow)
        {
            if (pDecoder->len < maxCobsBytes)
            {
                pDecoder->buf[pDecoder->len++] = byte;
            }
            else
            {
                pDecoder->bOverflow = true;
                pDecoder->overflowErrors++;
            }
        }
    }
}

/* ==== Static Function Implementations ===================================== */

/**
 * @brief COBS-decodes and CRC-verifies the buffered frame, dispatching
 *        @p pCallback on success.
 */
static void
s_processBuffer
(
    vsoFrameDecoder_t *pDecoder,
    vsoFrameCallback_t pCallback,
    void              *pUserData
)
{
    uint8_t decoded[VSO_MAX_RAW_PACKET_SIZE];
    size_t  decodedLen = 0U;

    if (!vsoCobsDecode(
            pDecoder->buf, pDecoder->len, decoded, sizeof(decoded), &decodedLen
        ))
    {
        pDecoder->cobsErrors++;
        return;
    }

    if (decodedLen < (VSO_HEADER_SIZE + VSO_CRC_SIZE))
    {
        pDecoder->lengthErrors++;
        return;
    }

    size_t   packetLen = decodedLen - VSO_CRC_SIZE;
    uint16_t expectedCrc =
        (uint16_t)((uint32_t)decoded[packetLen] |
                   ((uint32_t)decoded[packetLen + 1U] << 8U));
    uint16_t actualCrc = vsoCrc16(decoded, packetLen);

    if (actualCrc != expectedCrc)
    {
        pDecoder->crcErrors++;
        return;
    }

    pDecoder->framesOk++;
    if (pCallback != NULL)
    {
        pCallback(decoded, packetLen, pUserData);
    }
}
