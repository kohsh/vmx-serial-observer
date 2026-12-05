/**
 * @file PanelProtocol.cpp
 * @brief Implementation of `VsoFrontPanel` wire framing and streaming RGB565 parser.
 * @ingroup vso_client_front_panel_sim
 */

#include <vso/client_front_panel_sim/PanelProtocol.h>

#include <algorithm>
#include <cstring>

namespace vso::client_front_panel_sim
{

std::array<uint8_t, kCommandPacketSize> encodeEncoderCmd(uint8_t enc_id, int8_t detents)
{
    return {
        static_cast<uint8_t>('E'),
        enc_id,
        static_cast<uint8_t>(detents),
        0u,
    };
}

std::array<uint8_t, kCommandPacketSize> encodeButtonCmd(uint8_t btn_id, bool pressed)
{
    return {
        static_cast<uint8_t>('B'),
        btn_id,
        static_cast<uint8_t>(pressed ? 1u : 0u),
        0u,
    };
}

std::optional<FrameHeader> parseFrameHeader(const uint8_t *hdr, size_t len)
{
    if (hdr == nullptr || len < kFrameHeaderSize)
    {
        return std::nullopt;
    }
    if (hdr[0] != static_cast<uint8_t>('V') || hdr[1] != static_cast<uint8_t>('F'))
    {
        return std::nullopt;
    }

    const uint16_t width = static_cast<uint16_t>(
        static_cast<uint16_t>(hdr[4]) | static_cast<uint16_t>(static_cast<uint16_t>(hdr[5]) << 8u));
    const uint16_t height = static_cast<uint16_t>(
        static_cast<uint16_t>(hdr[6]) | static_cast<uint16_t>(static_cast<uint16_t>(hdr[7]) << 8u));
    if (width != kLcdWidth || height != kLcdHeight)
    {
        return std::nullopt;
    }

    FrameHeader parsed{};
    parsed.led_on        = (hdr[2] != 0u);
    parsed.backlight_pct = std::min<uint8_t>(hdr[3], 100u);
    parsed.width         = width;
    parsed.height        = height;
    return parsed;
}

uint8_t backlightOverlayAlpha(uint8_t backlight_pct)
{
    const uint8_t clamped = std::min<uint8_t>(backlight_pct, 100u);
    return static_cast<uint8_t>(((100u - static_cast<unsigned>(clamped)) * 255u) / 100u);
}

FrameStreamParser::FrameStreamParser()
    : payload_buf_(kFramePayloadSize, 0u)
{
    scratch_frame_.pixels.resize(kFramePixelCount, 0u);
}

void FrameStreamParser::reset()
{
    state_       = State::SyncMagic0;
    hdr_pos_     = 0u;
    payload_pos_ = 0u;
}

size_t FrameStreamParser::feed(
    const uint8_t                                  *data,
    size_t                                          len,
    const std::function<void(const PanelFrame &)> &on_frame)
{
    if (data == nullptr || len == 0u)
    {
        return 0u;
    }

    size_t emitted = 0u;
    size_t idx     = 0u;

    while (idx < len)
    {
        switch (state_)
        {
            case State::SyncMagic0:
            {
                if (data[idx] == static_cast<uint8_t>('V'))
                {
                    hdr_buf_[0] = data[idx];
                    hdr_pos_    = 1u;
                    state_      = State::SyncMagic1;
                }
                else
                {
                    ++resync_drops_;
                }
                ++idx;
                break;
            }

            case State::SyncMagic1:
            {
                if (data[idx] == static_cast<uint8_t>('F'))
                {
                    hdr_buf_[1] = data[idx];
                    hdr_pos_    = 2u;
                    state_      = State::ReadHeaderRest;
                    ++idx;
                }
                else if (data[idx] == static_cast<uint8_t>('V'))
                {
                    // The previous 'V' was stray; keep this new 'V' as magic[0].
                    ++resync_drops_;
                    hdr_buf_[0] = data[idx];
                    hdr_pos_    = 1u;
                    ++idx;
                }
                else
                {
                    resync_drops_ += 2u;
                    hdr_pos_ = 0u;
                    state_   = State::SyncMagic0;
                    ++idx;
                }
                break;
            }

            case State::ReadHeaderRest:
            {
                const size_t need = kFrameHeaderSize - hdr_pos_;
                const size_t take = std::min(need, len - idx);
                std::memcpy(hdr_buf_ + hdr_pos_, data + idx, take);
                hdr_pos_ += take;
                idx += take;

                if (hdr_pos_ == kFrameHeaderSize)
                {
                    const auto parsed = parseFrameHeader(hdr_buf_, kFrameHeaderSize);
                    if (parsed.has_value())
                    {
                        cur_header_  = *parsed;
                        payload_pos_ = 0u;
                        state_       = State::ReadPayload;
                    }
                    else
                    {
                        // Header had 'V','F' magic but invalid dimensions; rescan bytes [1..7]
                        // for any embedded 'V','F' sequence.
                        uint8_t saved[kFrameHeaderSize];
                        std::memcpy(saved, hdr_buf_, kFrameHeaderSize);
                        ++resync_drops_; // Drop saved[0] ('V').
                        hdr_pos_ = 0u;
                        state_   = State::SyncMagic0;
                        // Re-feed saved[1..7] recursively (tiny 7-byte buffer, cannot emit a frame).
                        (void)feed(saved + 1u, kFrameHeaderSize - 1u, on_frame);
                    }
                }
                break;
            }

            case State::ReadPayload:
            {
                const size_t need = kFramePayloadSize - payload_pos_;
                const size_t take = std::min(need, len - idx);
                std::memcpy(payload_buf_.data() + payload_pos_, data + idx, take);
                payload_pos_ += take;
                idx += take;

                if (payload_pos_ == kFramePayloadSize)
                {
                    scratch_frame_.header = cur_header_;
                    for (size_t px = 0u; px < kFramePixelCount; ++px)
                    {
                        const uint16_t lo = payload_buf_[px * 2u];
                        const uint16_t hi = payload_buf_[px * 2u + 1u];
                        scratch_frame_.pixels[px] =
                            static_cast<uint16_t>(lo | static_cast<uint16_t>(hi << 8u));
                    }
                    ++frames_decoded_;
                    ++emitted;
                    state_       = State::SyncMagic0;
                    hdr_pos_     = 0u;
                    payload_pos_ = 0u;

                    if (on_frame)
                    {
                        on_frame(scratch_frame_);
                    }
                }
                break;
            }
        }
    }

    return emitted;
}

} // namespace vso::client_front_panel_sim
