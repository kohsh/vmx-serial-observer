/**
 * @file frame.h
 * @ingroup vso_wire_protocol
 * @brief Wire frame encoder and zero-allocation streaming COBS + CRC-16 frame decoder.
 */
#pragma once

#include <vso/wire_protocol/vmx_serial_if.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Callback invoked for each CRC-verified decoded packet (`[header][payload]`).
 *
 * @param packet     Pointer to transient decoded packet bytes (valid only during callback).
 * @param packet_len Length of @p packet in bytes (excluding CRC trailer).
 * @param user_data  Opaque context pointer passed to vso_frame_decoder_feed().
 */
typedef void (*vso_frame_callback_t)(
    const uint8_t *packet,
    size_t         packet_len,
    void          *user_data);

/**
 * @brief Streaming COBS + CRC-16 frame receiver with fixed static storage (zero malloc).
 */
typedef struct vso_frame_decoder
{
    uint8_t  buf[VSO_MAX_ENCODED_FRAME_SIZE]; /**< Accumulation buffer for the current wire frame. */
    size_t   len;                             /**< Current byte count accumulated in `vso_frame_decoder_t::buf`. */
    bool     overflow;                        /**< True while discarding an oversize frame until next 0x00. */
    uint32_t frames_ok;                       /**< Total CRC-verified frames dispatched. */
    uint32_t crc_errors;                      /**< Frames rejected due to CRC-16 mismatch. */
    uint32_t cobs_errors;                     /**< Frames rejected due to malformed COBS encoding. */
    uint32_t length_errors;                   /**< Frames shorter than header + CRC after COBS decode. */
    uint32_t overflow_errors;                 /**< Oversize bursts truncated before seeing 0x00. */
} vso_frame_decoder_t;

/**
 * @brief Appends CRC-16 (LE), COBS-encodes, and terminates with `VSO_FRAME_DELIMITER`.
 *
 * @param packet     Unframed packet bytes (`[header][payload]`).
 * @param packet_len Length of @p packet; must be in `[VSO_HEADER_SIZE, VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE]`.
 * @param out_buf    Destination buffer (at least `VSO_MAX_ENCODED_FRAME_SIZE` bytes recommended).
 * @param out_cap    Capacity of @p out_buf in bytes.
 * @param out_len    Receives total encoded frame length including trailing `0x00` delimiter.
 * @return true on success, false on invalid arguments, invalid packet length, or insufficient capacity.
 */
bool vso_frame_encode(
    const uint8_t *packet,
    size_t         packet_len,
    uint8_t       *out_buf,
    size_t         out_cap,
    size_t        *out_len);

/**
 * @brief Initializes a frame decoder and zeros all buffer state and error/frame counters.
 * @param dec Decoder instance to initialize (no-op if NULL).
 */
void vso_frame_decoder_init(vso_frame_decoder_t *dec);

/**
 * @brief Resets in-progress RX buffer state while preserving cumulative diagnostic counters.
 *
 * Typically called when the underlying transport disconnects so stale partial bytes do
 * not corrupt the next connection's first frame.
 *
 * @param dec Decoder instance to reset (no-op if NULL).
 */
void vso_frame_decoder_reset(vso_frame_decoder_t *dec);

/**
 * @brief Feeds arbitrary chunks of wire bytes into the streaming frame decoder.
 *
 * Invokes @p cb synchronously for every valid, CRC-verified frame completed in @p data.
 * Consecutive `0x00` idle delimiters are ignored, and corrupted or oversize frames
 * self-synchronize at the next `0x00` boundary.
 *
 * @param dec       Initialized frame decoder.
 * @param data      Incoming wire byte chunk.
 * @param data_len  Number of bytes in @p data.
 * @param cb        Callback invoked per valid decoded packet (may be NULL to count only).
 * @param user_data Opaque pointer forwarded to @p cb.
 */
void vso_frame_decoder_feed(
    vso_frame_decoder_t *dec,
    const uint8_t       *data,
    size_t               data_len,
    vso_frame_callback_t cb,
    void                *user_data);

#ifdef __cplusplus
}
#endif
