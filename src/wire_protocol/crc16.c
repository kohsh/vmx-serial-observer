/**
 * @file crc16.c
 * @brief Bitwise CRC-16/CCITT-FALSE implementation (zero ROM lookup table overhead).
 */
#include <vso/wire_protocol/crc16.h>

uint16_t
vso_crc16_update(uint16_t crc, const uint8_t *data, size_t len)
{
    if ((data == NULL) || (len == 0u))
    {
        return crc;
    }

    for (size_t i = 0u; i < len; ++i)
    {
        crc ^= (uint16_t)((uint16_t)data[i] << 8u);
        for (uint8_t bit = 0u; bit < 8u; ++bit)
        {
            if ((crc & 0x8000u) != 0u)
            {
                crc = (uint16_t)((crc << 1u) ^ 0x1021u);
            }
            else
            {
                crc = (uint16_t)(crc << 1u);
            }
        }
    }

    return crc;
}

uint16_t
vso_crc16(const uint8_t *data, size_t len)
{
    return vso_crc16_update(VSO_CRC16_INIT, data, len);
}
