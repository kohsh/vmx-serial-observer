#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VSO_CRC16_INIT ((uint16_t)0xFFFFu)

/**
 * @brief Updates a running CRC-16/CCITT-FALSE checksum (poly 0x1021, init 0xFFFF).
 */
uint16_t vso_crc16_update(uint16_t crc, const uint8_t *data, size_t len);

/**
 * @brief Computes CRC-16/CCITT-FALSE over @p data[0..len).
 */
uint16_t vso_crc16(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif
