#pragma once

#include <vso/protocol/vmx_serial_if.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Callback invoked for each CRC-verified decoded packet ([header][payload]).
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
    uint8_t  buf[VSO_MAX_ENCODED_FRAME_SIZE];
    size_t   len;
    bool     overflow;
    uint32_t frames_ok;
    uint32_t crc_errors;
    uint32_t cobs_errors;
    uint32_t length_errors;
    uint32_t overflow_errors;
} vso_frame_decoder_t;

/**
 * @brief Appends CRC-16 (LE), COBS-encodes, and appends 0x00 delimiter.
 *
 * @param packet     Unframed packet bytes ([header][payload]).
 * @param packet_len Length of @p packet; must be in [VSO_HEADER_SIZE, VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE].
 * @param out_buf    Destination buffer (at least VSO_MAX_ENCODED_FRAME_SIZE bytes recommended).
 * @param out_cap    Capacity of @p out_buf in bytes.
 * @param out_len    Receives total encoded frame length including trailing 0x00 delimiter.
 */
bool vso_frame_encode(
    const uint8_t *packet,
    size_t         packet_len,
    uint8_t       *out_buf,
    size_t         out_cap,
    size_t        *out_len);

/**
 * @brief Initializes a frame decoder and zeros all error/frame counters.
 */
void vso_frame_decoder_init(vso_frame_decoder_t *dec);

/**
 * @brief Resets in-progress RX buffer state while preserving stats counters.
 */
void vso_frame_decoder_reset(vso_frame_decoder_t *dec);

/**
 * @brief Feeds arbitrary chunks of wire bytes into the streaming frame decoder.
 *
 * Invokes @p cb synchronously for every valid, CRC-verified frame completed in @p data.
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
