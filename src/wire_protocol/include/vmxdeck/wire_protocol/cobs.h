/**
 * @file cobs.h
 * @ingroup vmxdeck_wire_protocol
 * @brief Consistent Overhead Byte Stuffing (COBS) encoder and decoder.
 */
#pragma once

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
 * @brief COBS-encodes @p inLen bytes from @p pIn into @p pOut.
 *
 * The encoded output contains no `0x00` bytes and does **not** append a
 * trailing frame delimiter. Callers should size @p pOut to at least
 * `VMXDECK_COBS_MAX_ENCODED_SIZE(inLen)` bytes.
 *
 * @param pIn     Input byte buffer (may be NULL only when @p inLen is 0).
 * @param inLen   Number of raw input bytes.
 * @param pOut    Destination buffer for encoded bytes.
 * @param outCap  Capacity of @p pOut in bytes.
 * @param pOutLen Receives the number of encoded bytes written.
 * @return true on success, false on invalid arguments or insufficient capacity.
 */
bool vmxDeckCobsEncode(
    const uint8_t *pIn,
    size_t         inLen,
    uint8_t       *pOut,
    size_t         outCap,
    size_t        *pOutLen
);

/**
 * @brief Decodes a COBS-encoded buffer (excluding any trailing `0x00`
 *        delimiter).
 *
 * @param pIn     COBS-encoded input bytes (must be non-empty and free of
 *                `0x00`).
 * @param inLen   Length of @p pIn in bytes.
 * @param pOut    Destination buffer for decoded bytes.
 * @param outCap  Capacity of @p pOut in bytes.
 * @param pOutLen Receives the number of decoded bytes written.
 * @return true on success, false if input is empty, contains a `0x00` byte, is
 *         malformed/truncated, or exceeds @p outCap.
 */
bool vmxDeckCobsDecode(
    const uint8_t *pIn,
    size_t         inLen,
    uint8_t       *pOut,
    size_t         outCap,
    size_t        *pOutLen
);

#ifdef __cplusplus
}
#endif
