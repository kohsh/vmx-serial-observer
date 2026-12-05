/**
 * @file crc16.h
 * @ingroup vso_wire_protocol
 * @brief CRC-16/CCITT-FALSE checksum helpers (polynomial 0x1021, initial value 0xFFFF).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Initial accumulator seed for CRC-16/CCITT-FALSE. */
#define VSO_CRC16_INIT ((uint16_t)0xFFFFu)

/**
 * @brief Updates a running CRC-16/CCITT-FALSE checksum over @p data[0..len).
 *
 * @param crc  Previous accumulator value (start with `VSO_CRC16_INIT`).
 * @param data Pointer to input bytes (no-op if NULL or @p len is 0).
 * @param len  Number of bytes to fold into @p crc.
 * @return Updated 16-bit CRC value.
 */
uint16_t vso_crc16_update(uint16_t crc, const uint8_t *data, size_t len);

/**
 * @brief Computes one-shot CRC-16/CCITT-FALSE over @p data[0..len).
 *
 * @param data Pointer to input bytes (returns `VSO_CRC16_INIT` if NULL or empty).
 * @param len  Number of input bytes.
 * @return Computed 16-bit CRC value.
 */
uint16_t vso_crc16(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif
