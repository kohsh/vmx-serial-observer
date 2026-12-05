/**
 * @file cobs.c
 * @brief Implementation of Consistent Overhead Byte Stuffing (COBS) encode/decode.
 */
#include <vso/wire_protocol/cobs.h>

bool
vso_cobs_encode(
    const uint8_t *in,
    size_t         in_len,
    uint8_t       *out,
    size_t         out_cap,
    size_t        *out_len)
{
    if ((out == NULL) || (out_len == NULL) || ((in == NULL) && (in_len > 0u)))
    {
        return false;
    }

    if (out_cap == 0u)
    {
        return false;
    }

    size_t  code_idx  = 0u;
    size_t  write_idx = 1u;
    uint8_t code      = 1u;

    for (size_t read_idx = 0u; read_idx < in_len; ++read_idx)
    {
        uint8_t byte = in[read_idx];

        if (byte == 0u)
        {
            out[code_idx] = code;
            if (write_idx >= out_cap)
            {
                return false;
            }
            code_idx = write_idx;
            write_idx++;
            code = 1u;
        }
        else
        {
            if (write_idx >= out_cap)
            {
                return false;
            }
            out[write_idx] = byte;
            write_idx++;
            code++;

            if (code == 0xFFu)
            {
                out[code_idx] = code;
                if (write_idx >= out_cap)
                {
                    return false;
                }
                code_idx = write_idx;
                write_idx++;
                code = 1u;
            }
        }
    }

    out[code_idx] = code;
    *out_len = write_idx;
    return true;
}

bool
vso_cobs_decode(
    const uint8_t *in,
    size_t         in_len,
    uint8_t       *out,
    size_t         out_cap,
    size_t        *out_len)
{
    if ((in == NULL) || (in_len == 0u) || (out_len == NULL) || ((out == NULL) && (out_cap > 0u)))
    {
        return false;
    }

    size_t read_idx  = 0u;
    size_t write_idx = 0u;

    while (read_idx < in_len)
    {
        uint8_t code = in[read_idx];
        if (code == 0u)
        {
            return false;
        }
        read_idx++;

        size_t copy_len = (size_t)(code - 1u);
        if (copy_len > (in_len - read_idx))
        {
            return false;
        }

        for (size_t i = 0u; i < copy_len; ++i)
        {
            uint8_t byte = in[read_idx++];
            if (byte == 0u)
            {
                return false;
            }
            if (write_idx >= out_cap)
            {
                return false;
            }
            out[write_idx++] = byte;
        }

        if ((code < 0xFFu) && (read_idx < in_len))
        {
            if (write_idx >= out_cap)
            {
                return false;
            }
            out[write_idx++] = 0u;
        }
    }

    *out_len = write_idx;
    return true;
}
