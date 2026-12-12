/**
 * @file cobs.c
 * @brief Implementation of Consistent Overhead Byte Stuffing (COBS)
 *        encode/decode.
 */

/* ==== Application Includes ================================================ */

#include <vmxdeck/wire_protocol/cobs.h>

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckCobsEncode
(
    const uint8_t *pIn,
    size_t         inLen,
    uint8_t       *pOut,
    size_t         outCap,
    size_t        *pOutLen
)
{
    if ((pOut == NULL) || (pOutLen == NULL) || ((pIn == NULL) && (inLen > 0U)))
    {
        return false;
    }

    if (outCap == 0U)
    {
        return false;
    }

    size_t  codeIdx  = 0U;
    size_t  writeIdx = 1U;
    uint8_t code     = 1U;

    for (size_t readIdx = 0U; readIdx < inLen; ++readIdx)
    {
        uint8_t byte = pIn[readIdx];

        if (byte == 0U)
        {
            pOut[codeIdx] = code;
            if (writeIdx >= outCap)
            {
                return false;
            }
            codeIdx = writeIdx;
            writeIdx++;
            code = 1U;
        }
        else
        {
            if (writeIdx >= outCap)
            {
                return false;
            }
            pOut[writeIdx] = byte;
            writeIdx++;
            code++;

            if (code == 0xFFU)
            {
                pOut[codeIdx] = code;
                if (writeIdx >= outCap)
                {
                    return false;
                }
                codeIdx = writeIdx;
                writeIdx++;
                code = 1U;
            }
        }
    }

    pOut[codeIdx] = code;
    *pOutLen      = writeIdx;
    return true;
}

bool
vmxDeckCobsDecode
(
    const uint8_t *pIn,
    size_t         inLen,
    uint8_t       *pOut,
    size_t         outCap,
    size_t        *pOutLen
)
{
    if ((pIn == NULL) || (inLen == 0U) || (pOutLen == NULL) ||
        ((pOut == NULL) && (outCap > 0U)))
    {
        return false;
    }

    size_t readIdx  = 0U;
    size_t writeIdx = 0U;

    while (readIdx < inLen)
    {
        uint8_t code = pIn[readIdx];
        if (code == 0U)
        {
            return false;
        }
        readIdx++;

        size_t copyLen = (size_t)(code - 1U);
        if (copyLen > (inLen - readIdx))
        {
            return false;
        }

        for (size_t i = 0U; i < copyLen; ++i)
        {
            uint8_t byte = pIn[readIdx++];
            if (byte == 0U)
            {
                return false;
            }
            if (writeIdx >= outCap)
            {
                return false;
            }
            pOut[writeIdx++] = byte;
        }

        if ((code < 0xFFU) && (readIdx < inLen))
        {
            if (writeIdx >= outCap)
            {
                return false;
            }
            pOut[writeIdx++] = 0U;
        }
    }

    *pOutLen = writeIdx;
    return true;
}
