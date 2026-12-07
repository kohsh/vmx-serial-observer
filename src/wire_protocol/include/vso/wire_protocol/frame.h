/**
 * @file frame.h
 * @ingroup vso_wire_protocol
 * @brief Wire frame encoder and zero-allocation streaming COBS + CRC-16 frame
 *        decoder.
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

/* ==== Types =============================================================== */

/**
 * @brief Callback invoked for each CRC-verified decoded packet
 *        (`[header][payload]`).
 *
 * @param pPacket   Pointer to transient decoded packet bytes (valid only during
 *                  callback).
 * @param packetLen Length of @p pPacket in bytes (excluding CRC trailer).
 * @param pUserData Opaque context pointer passed to vsoFrameDecoderFeed().
 */
typedef void (*vsoFrameCallback_t)(
    const uint8_t *pPacket,
    size_t         packetLen,
    void          *pUserData
);

/**
 * @brief Streaming COBS + CRC-16 frame receiver with fixed static storage
 *        (zero malloc).
 */
typedef struct vsoFrameDecoder
{
    /** @brief Accumulation buffer for the current wire frame. */
    uint8_t buf[VSO_MAX_ENCODED_FRAME_SIZE];
    /** @brief Current byte count accumulated in `vsoFrameDecoder_t::buf`. */
    size_t len;
    /** @brief True while discarding an oversize frame until next 0x00. */
    bool bOverflow;
    /** @brief Total CRC-verified frames dispatched. */
    uint32_t framesOk;
    /** @brief Frames rejected due to CRC-16 mismatch. */
    uint32_t crcErrors;
    /** @brief Frames rejected due to malformed COBS encoding. */
    uint32_t cobsErrors;
    /** @brief Frames shorter than header + CRC after COBS decode. */
    uint32_t lengthErrors;
    /** @brief Oversize bursts truncated before seeing 0x00. */
    uint32_t overflowErrors;
} vsoFrameDecoder_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Appends CRC-16 (LE), COBS-encodes, and terminates with
 *        `VSO_FRAME_DELIMITER`.
 *
 * @param pPacket   Unframed packet bytes (`[header][payload]`).
 * @param packetLen Length of @p pPacket; must be in
 *                  `[VSO_HEADER_SIZE, VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE]`.
 * @param pOutBuf   Destination buffer (at least `VSO_MAX_ENCODED_FRAME_SIZE`
 *                  bytes recommended).
 * @param outCap    Capacity of @p pOutBuf in bytes.
 * @param pOutLen   Receives total encoded frame length including trailing
 *                  `0x00` delimiter.
 * @return true on success, false on invalid arguments, invalid packet length,
 *         or insufficient capacity.
 */
bool vsoFrameEncode(
    const uint8_t *pPacket,
    size_t         packetLen,
    uint8_t       *pOutBuf,
    size_t         outCap,
    size_t        *pOutLen
);

/**
 * @brief Initializes a frame decoder and zeros all buffer state and error/frame
 *        counters.
 * @param pDecoder Decoder instance to initialize (no-op if NULL).
 */
void vsoFrameDecoderInit(vsoFrameDecoder_t *pDecoder);

/**
 * @brief Resets in-progress RX buffer state while preserving cumulative
 *        diagnostic counters.
 *
 * Typically called when the underlying transport disconnects so stale partial
 * bytes do not corrupt the next connection's first frame.
 *
 * @param pDecoder Decoder instance to reset (no-op if NULL).
 */
void vsoFrameDecoderReset(vsoFrameDecoder_t *pDecoder);

/**
 * @brief Feeds arbitrary chunks of wire bytes into the streaming frame decoder.
 *
 * Invokes @p pCallback synchronously for every valid, CRC-verified frame
 * completed in @p pData. Consecutive `0x00` idle delimiters are ignored, and
 * corrupted or oversize frames self-synchronize at the next `0x00` boundary.
 *
 * @param pDecoder  Initialized frame decoder.
 * @param pData     Incoming wire byte chunk.
 * @param dataLen   Number of bytes in @p pData.
 * @param pCallback Callback invoked per valid decoded packet (may be NULL to
 *                  count only).
 * @param pUserData Opaque pointer forwarded to @p pCallback.
 */
void vsoFrameDecoderFeed(
    vsoFrameDecoder_t *pDecoder,
    const uint8_t     *pData,
    size_t             dataLen,
    vsoFrameCallback_t pCallback,
    void              *pUserData
);

#ifdef __cplusplus
}
#endif
