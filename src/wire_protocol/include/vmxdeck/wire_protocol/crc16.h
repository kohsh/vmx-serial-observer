/**
 * @file crc16.h
 * @ingroup vmxdeck_wire_protocol
 * @brief CRC-16/CCITT-FALSE checksum helpers (polynomial 0x1021, initial value
 *        0xFFFF).
 */
#pragma once

/* ==== Standard Library Includes =========================================== */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Initial accumulator seed for CRC-16/CCITT-FALSE. */
#define VMXDECK_CRC16_INIT ((uint16_t)0xFFFFU)

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Updates a running CRC-16/CCITT-FALSE checksum over @p pData[0..len).
 *
 * @param crc   Previous accumulator value (start with `VMXDECK_CRC16_INIT`).
 * @param pData Pointer to input bytes (no-op if NULL or @p len is 0).
 * @param len   Number of bytes to fold into @p crc.
 * @return Updated 16-bit CRC value.
 */
uint16_t vmxDeckCrc16Update(uint16_t crc, const uint8_t *pData, size_t len);

/**
 * @brief Computes one-shot CRC-16/CCITT-FALSE over @p pData[0..len).
 *
 * @param pData Pointer to input bytes (returns `VMXDECK_CRC16_INIT` if NULL or
 *              empty).
 * @param len   Number of input bytes.
 * @return Computed 16-bit CRC value.
 */
uint16_t vmxDeckCrc16(const uint8_t *pData, size_t len);

#ifdef __cplusplus
}
#endif
