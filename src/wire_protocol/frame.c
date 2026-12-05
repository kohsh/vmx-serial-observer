/**
 * @file frame.c
 * @brief Wire frame encoder and streaming COBS + CRC-16 frame decoder implementation.
 */
#include <vso/wire_protocol/frame.h>
#include <vso/wire_protocol/cobs.h>
#include <vso/wire_protocol/crc16.h>

#include <string.h>

bool
vso_frame_encode(
    const uint8_t *packet,
    size_t         packet_len,
    uint8_t       *out_buf,
    size_t         out_cap,
    size_t        *out_len)
{
    if ((packet == NULL) || (out_buf == NULL) || (out_len == NULL))
    {
        return false;
    }

    if ((packet_len < VSO_HEADER_SIZE) ||
        (packet_len > (VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE)))
    {
        return false;
    }

    uint8_t raw[VSO_MAX_RAW_PACKET_SIZE];
    memcpy(raw, packet, packet_len);

    uint16_t crc = vso_crc16(raw, packet_len);
    raw[packet_len]      = (uint8_t)(crc & 0xFFu);
    raw[packet_len + 1u] = (uint8_t)((crc >> 8u) & 0xFFu);

    if (out_cap < 2u)
    {
        return false;
    }

    size_t encoded_len = 0u;
    if (!vso_cobs_encode(raw, packet_len + VSO_CRC_SIZE, out_buf, out_cap - 1u, &encoded_len))
    {
        return false;
    }

    out_buf[encoded_len] = VSO_FRAME_DELIMITER;
    *out_len = encoded_len + 1u;
    return true;
}

void
vso_frame_decoder_init(vso_frame_decoder_t *dec)
{
    if (dec == NULL)
    {
        return;
    }

    memset(dec, 0, sizeof(*dec));
}

void
vso_frame_decoder_reset(vso_frame_decoder_t *dec)
{
    if (dec == NULL)
    {
        return;
    }

    dec->len      = 0u;
    dec->overflow = false;
}

/**
 * @brief COBS-decodes and CRC-verifies the buffered frame, dispatching @p cb on success.
 */
static void
vso_frame_process_buffer(
    vso_frame_decoder_t *dec,
    vso_frame_callback_t cb,
    void                *user_data)
{
    uint8_t decoded[VSO_MAX_RAW_PACKET_SIZE];
    size_t  decoded_len = 0u;

    if (!vso_cobs_decode(dec->buf, dec->len, decoded, sizeof(decoded), &decoded_len))
    {
        dec->cobs_errors++;
        return;
    }

    if (decoded_len < (VSO_HEADER_SIZE + VSO_CRC_SIZE))
    {
        dec->length_errors++;
        return;
    }

    size_t   packet_len   = decoded_len - VSO_CRC_SIZE;
    uint16_t expected_crc = (uint16_t)((uint16_t)decoded[packet_len] |
                                       ((uint16_t)decoded[packet_len + 1u] << 8u));
    uint16_t actual_crc   = vso_crc16(decoded, packet_len);

    if (actual_crc != expected_crc)
    {
        dec->crc_errors++;
        return;
    }

    dec->frames_ok++;
    if (cb != NULL)
    {
        cb(decoded, packet_len, user_data);
    }
}

void
vso_frame_decoder_feed(
    vso_frame_decoder_t *dec,
    const uint8_t       *data,
    size_t               data_len,
    vso_frame_callback_t cb,
    void                *user_data)
{
    if ((dec == NULL) || (data == NULL) || (data_len == 0u))
    {
        return;
    }

    const size_t max_cobs_bytes = VSO_COBS_MAX_ENCODED_SIZE(VSO_MAX_RAW_PACKET_SIZE);

    for (size_t i = 0u; i < data_len; ++i)
    {
        uint8_t byte = data[i];

        if (byte == VSO_FRAME_DELIMITER)
        {
            if (dec->overflow)
            {
                dec->overflow = false;
                dec->len      = 0u;
            }
            else if (dec->len > 0u)
            {
                vso_frame_process_buffer(dec, cb, user_data);
                dec->len = 0u;
            }
        }
        else if (!dec->overflow)
        {
            if (dec->len < max_cobs_bytes)
            {
                dec->buf[dec->len++] = byte;
            }
            else
            {
                dec->overflow = true;
                dec->overflow_errors++;
            }
        }
    }
}
