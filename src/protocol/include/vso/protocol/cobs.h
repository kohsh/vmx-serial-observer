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
 * Output contains no 0x00 bytes and does NOT include a trailing frame delimiter.
 * Caller must ensure @p out_cap >= VSO_COBS_MAX_ENCODED_SIZE(in_len).
 *
 * @return true on success, false on invalid arguments or insufficient output capacity.
 */
bool vso_cobs_encode(
    const uint8_t *in,
    size_t         in_len,
    uint8_t       *out,
    size_t         out_cap,
    size_t        *out_len);

/**
 * @brief Decodes a COBS-encoded buffer (excluding any 0x00 frame delimiter).
 *
 * @return true on success, false if input is empty, contains a 0x00 byte, is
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
