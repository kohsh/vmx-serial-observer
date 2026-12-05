/**
 * @file cobs.h
 * @ingroup vso_wire_protocol
 * @brief Consistent Overhead Byte Stuffing (COBS) encoder and decoder.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief COBS-encodes @p in_len bytes from @p in into @p out.
 *
 * The encoded output contains no `0x00` bytes and does **not** append a trailing
 * frame delimiter. Callers should size @p out to at least
 * `VSO_COBS_MAX_ENCODED_SIZE(in_len)` bytes.
 *
 * @param in      Input byte buffer (may be NULL only when @p in_len is 0).
 * @param in_len  Number of raw input bytes.
 * @param out     Destination buffer for encoded bytes.
 * @param out_cap Capacity of @p out in bytes.
 * @param out_len Receives the number of encoded bytes written.
 * @return true on success, false on invalid arguments or insufficient capacity.
 */
bool vso_cobs_encode(
    const uint8_t *in,
    size_t         in_len,
    uint8_t       *out,
    size_t         out_cap,
    size_t        *out_len);

/**
 * @brief Decodes a COBS-encoded buffer (excluding any trailing `0x00` delimiter).
 *
 * @param in      COBS-encoded input bytes (must be non-empty and free of `0x00`).
 * @param in_len  Length of @p in in bytes.
 * @param out     Destination buffer for decoded bytes.
 * @param out_cap Capacity of @p out in bytes.
 * @param out_len Receives the number of decoded bytes written.
 * @return true on success, false if input is empty, contains a `0x00` byte, is
 *         malformed/truncated, or exceeds @p out_cap.
 */
bool vso_cobs_decode(
    const uint8_t *in,
    size_t         in_len,
    uint8_t       *out,
    size_t         out_cap,
    size_t        *out_len);

#ifdef __cplusplus
}
#endif
