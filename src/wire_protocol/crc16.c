/**
 * @file crc16.c
 * @brief Bitwise CRC-16/CCITT-FALSE implementation (zero ROM lookup table
 *        overhead).
 */

/* ==== Application Includes ================================================ */

#include <vso/wire_protocol/crc16.h>

/* ==== Public Function Implementations ===================================== */

uint16_t
vsoCrc16Update
(
    uint16_t       crc,
    const uint8_t *pData,
    size_t         len
)
{
    if ((pData == NULL) || (len == 0U))
    {
        return crc;
    }

    for (size_t i = 0U; i < len; ++i)
    {
        crc ^= (uint16_t)((uint32_t)pData[i] << 8U);
        for (uint8_t bit = 0U; bit < 8U; ++bit)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = (uint16_t)(((uint32_t)crc << 1U) ^ 0x1021U);
            }
            else
            {
                crc = (uint16_t)((uint32_t)crc << 1U);
            }
        }
    }

    return crc;
}

uint16_t
vsoCrc16
(
    const uint8_t *pData,
    size_t         len
)
{
    return vsoCrc16Update(VSO_CRC16_INIT, pData, len);
}
