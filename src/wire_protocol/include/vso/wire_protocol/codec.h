/**
 * @file codec.h
 * @ingroup vso_wire_protocol
 * @brief Endian-safe little-endian packet serializer, deserializer, and UTF-8 name helper.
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
 * @brief Safely copies and truncates a UTF-8 string into a fixed VSO name buffer.
 *
 * Guarantees NUL termination inside a `VSO_MAX_NAME_LEN + 1` buffer and backs up
 * before any trailing UTF-8 continuation bytes so multi-byte code points are never split.
 *
 * @param dst     Destination buffer of at least `VSO_MAX_NAME_LEN + 1` bytes.
 * @param out_len Receives the copied byte length (excluding NUL).
 * @param src     Source UTF-8 byte sequence (may be NULL if @p src_len is 0).
 * @param src_len Byte length of @p src.
 */
void vso_copy_name(
    char       *dst,
    uint8_t    *out_len,
    const char *src,
    size_t      src_len);

/**
 * @brief Serializes @p msg into an unframed little-endian packet (`[header][payload]`).
 *
 * If `vso_header_t::version` is 0, `VSO_PROTOCOL_VERSION` is substituted automatically.
 * `vso_header_t::payload_len` is computed from the serialized payload size.
 *
 * @param msg     Message to serialize.
 * @param out_buf Destination packet buffer.
 * @param out_cap Capacity of @p out_buf in bytes.
 * @param out_len Receives total written packet length (header + payload).
 * @return `VSO_STATUS_OK` on success, `VSO_STATUS_ERR_UNKNOWN_MSG` for an unrecognized
 *         message type, or `VSO_STATUS_ERR_BAD_PAYLOAD` on invalid fields or capacity.
 */
vso_status_t vso_encode_packet(
    const vso_message_t *msg,
    uint8_t             *out_buf,
    size_t               out_cap,
    size_t              *out_len);

/**
 * @brief Deserializes and validates an unframed packet (`[header][payload]`) into @p out_msg.
 *
 * Validates protocol version (`VSO_PROTOCOL_VERSION`), exact payload byte length
 * (no trailing garbage), enum ranges, boolean fields (0/1), `vso_uq1_15_t` bounds,
 * and `vso_device_updated_t::field_mask` / `vso_session_updated_t::field_mask` bits.
 *
 * @param packet     CRC-verified packet bytes.
 * @param packet_len Length of @p packet in bytes.
 * @param out_msg    Destination message structure (zero-initialized before decoding).
 * @return `VSO_STATUS_OK` on success, `VSO_STATUS_ERR_VERSION_MISMATCH`,
 *         `VSO_STATUS_ERR_UNKNOWN_MSG`, or `VSO_STATUS_ERR_BAD_PAYLOAD`.
 */
vso_status_t vso_decode_packet(
    const uint8_t *packet,
    size_t         packet_len,
    vso_message_t *out_msg);

/**
 * @brief Convenience helper that serializes @p msg and frames it (CRC-16 + COBS + `0x00`).
 *
 * @param msg       Message to encode and frame.
 * @param out_frame Destination wire frame buffer (at least `VSO_MAX_ENCODED_FRAME_SIZE` bytes).
 * @param out_cap   Capacity of @p out_frame in bytes.
 * @param out_len   Receives total wire frame length including trailing `0x00` delimiter.
 * @return `VSO_STATUS_OK` on success or an error `vso_status_t`.
 */
vso_status_t vso_encode_message(
    const vso_message_t *msg,
    uint8_t             *out_frame,
    size_t               out_cap,
    size_t              *out_len);

#ifdef __cplusplus
}
#endif
