#pragma once

#include <vso/protocol/vmx_serial_if.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Safely copies and truncates a UTF-8 string into a fixed VSO name buffer
 *        (size VSO_MAX_NAME_LEN + 1), avoiding splitting multi-byte UTF-8 sequences
 *        and guaranteeing null termination.
 */
void vso_copy_name(
    char       *dst,
    uint8_t    *out_len,
    const char *src,
    size_t      src_len);

/**
 * @brief Serializes @p msg into an unframed little-endian packet ([header][payload]).
 *
 * If msg->header.version == 0, VSO_PROTOCOL_VERSION is written automatically.
 * Header payload_len is computed and written automatically.
 */
vso_status_t vso_encode_packet(
    const vso_message_t *msg,
    uint8_t             *out_buf,
    size_t               out_cap,
    size_t              *out_len);

/**
 * @brief Deserializes a verified unframed packet ([header][payload]) into @p out_msg.
 */
vso_status_t vso_decode_packet(
    const uint8_t *packet,
    size_t         packet_len,
    vso_message_t *out_msg);

/**
 * @brief Convenience helper: serializes @p msg and frames it (CRC-16 + COBS + 0x00).
 */
vso_status_t vso_encode_message(
    const vso_message_t *msg,
    uint8_t             *out_frame,
    size_t               out_cap,
    size_t              *out_len);

#ifdef __cplusplus
}
#endif
