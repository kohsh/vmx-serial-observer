/**
 * @file codec.h
 * @ingroup vso_wire_protocol
 * @brief Endian-safe little-endian packet serializer, deserializer, and UTF-8
 *        name helper.
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vso/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Safely copies and truncates a UTF-8 string into a fixed VSO name
 *        buffer.
 *
 * Guarantees NUL termination inside a `VSO_MAX_NAME_LEN + 1` buffer and backs
 * up before any trailing UTF-8 continuation bytes so multi-byte code points are
 * never split.
 *
 * @param pDst    Destination buffer of at least `VSO_MAX_NAME_LEN + 1` bytes.
 * @param pOutLen Receives the copied byte length (excluding NUL).
 * @param pSrc    Source UTF-8 byte sequence (may be NULL if @p srcLen is 0).
 * @param srcLen  Byte length of @p pSrc.
 */
void vsoCopyName(char *pDst, uint8_t *pOutLen, const char *pSrc, size_t srcLen);

/**
 * @brief Serializes @p pMsg into an unframed little-endian packet
 *        (`[header][payload]`).
 *
 * If `vsoHeader_t::version` is 0, `VSO_PROTOCOL_VERSION` is substituted
 * automatically. `vsoHeader_t::payloadLen` is computed from the serialized
 * payload size.
 *
 * @param pMsg    Message to serialize.
 * @param pOutBuf Destination packet buffer.
 * @param outCap  Capacity of @p pOutBuf in bytes.
 * @param pOutLen Receives total written packet length (header + payload).
 * @return `VSO_STATUS_OK` on success, `VSO_STATUS_ERR_UNKNOWN_MSG` for an
 *         unrecognized message type, or `VSO_STATUS_ERR_BAD_PAYLOAD` on invalid
 *         fields or capacity.
 */
vsoStatus_t vsoEncodePacket(
    const vsoMessage_t *pMsg,
    uint8_t            *pOutBuf,
    size_t              outCap,
    size_t             *pOutLen
);

/**
 * @brief Deserializes and validates an unframed packet (`[header][payload]`)
 *        into @p pOutMsg.
 *
 * Validates protocol version (`VSO_PROTOCOL_VERSION`), exact payload byte
 * length (no trailing garbage), enum ranges, boolean fields (0/1), `vsoUq115_t`
 * bounds, and `vsoDeviceUpdated_t::fieldMask` /
 * `vsoSessionUpdated_t::fieldMask` bits.
 *
 * @param pPacket   CRC-verified packet bytes.
 * @param packetLen Length of @p pPacket in bytes.
 * @param pOutMsg   Destination message structure (zero-initialized before
 *                  decoding).
 * @return `VSO_STATUS_OK` on success, `VSO_STATUS_ERR_VERSION_MISMATCH`,
 *         `VSO_STATUS_ERR_UNKNOWN_MSG`, or `VSO_STATUS_ERR_BAD_PAYLOAD`.
 */
vsoStatus_t vsoDecodePacket(
    const uint8_t *pPacket,
    size_t         packetLen,
    vsoMessage_t  *pOutMsg
);

/**
 * @brief Convenience helper that serializes @p pMsg and frames it
 *        (CRC-16 + COBS + `0x00`).
 *
 * @param pMsg      Message to encode and frame.
 * @param pOutFrame Destination wire frame buffer (at least
 *                  `VSO_MAX_ENCODED_FRAME_SIZE` bytes).
 * @param outCap    Capacity of @p pOutFrame in bytes.
 * @param pOutLen   Receives total wire frame length including trailing `0x00`
 *                  delimiter.
 * @return `VSO_STATUS_OK` on success or an error `vsoStatus_t`.
 */
vsoStatus_t vsoEncodeMessage(
    const vsoMessage_t *pMsg,
    uint8_t            *pOutFrame,
    size_t              outCap,
    size_t             *pOutLen
);

#ifdef __cplusplus
}
#endif
