/**
 * @file PanelProtocol.cpp
 * @brief Implementation of `VsoFrontPanel` wire framing and streaming RGB565
 * parser.
 * @ingroup vso_client_front_panel_sim
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/client_front_panel_sim/PanelProtocol.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <algorithm>
#include <cstring>

namespace vso::client_front_panel_sim
{

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

std::array<uint8_t, kCommandPacketSize> encodeEncoderCmd(uint8_t encId,
                                                         int8_t  detents)
{
    return {
        static_cast<uint8_t>('E'),
        encId,
        static_cast<uint8_t>(detents),
        0U,
    };
}

std::array<uint8_t, kCommandPacketSize> encodeButtonCmd(uint8_t btnId,
                                                        bool    bPressed)
{
    return {
        static_cast<uint8_t>('B'),
        btnId,
        static_cast<uint8_t>(bPressed ? 1U : 0U),
        0U,
    };
}

std::optional<FrameHeader> parseFrameHeader(const uint8_t *pHdr, size_t len)
{
    if (pHdr == nullptr || len < kFrameHeaderSize)
    {
        return std::nullopt;
    }
    if (pHdr[0] != static_cast<uint8_t>('V') ||
        pHdr[1] != static_cast<uint8_t>('F'))
    {
        return std::nullopt;
    }

    const auto width = static_cast<uint16_t>(
        static_cast<uint16_t>(pHdr[4]) |
        static_cast<uint16_t>(static_cast<uint16_t>(pHdr[5]) << 8U));
    const auto height = static_cast<uint16_t>(
        static_cast<uint16_t>(pHdr[6]) |
        static_cast<uint16_t>(static_cast<uint16_t>(pHdr[7]) << 8U));
    if (width != kLcdWidth || height != kLcdHeight)
    {
        return std::nullopt;
    }

    FrameHeader parsed{};
    parsed.bLedOn       = (pHdr[2] != 0U);
    parsed.backlightPct = std::min<uint8_t>(pHdr[3], 100U);
    parsed.width        = width;
    parsed.height       = height;
    return parsed;
}

uint8_t backlightOverlayAlpha(uint8_t backlightPct)
{
    const uint8_t clamped = std::min<uint8_t>(backlightPct, 100U);
    return static_cast<uint8_t>(
        ((100U - static_cast<unsigned>(clamped)) * 255U) / 100U);
}

FrameStreamParser::FrameStreamParser() : m_payloadBuf(kFramePayloadSize, 0U)
{
    m_scratchFrame.pixels.resize(kFramePixelCount, 0U);
}

void FrameStreamParser::reset()
{
    m_state      = State::SyncMagic0;
    m_hdrPos     = 0U;
    m_payloadPos = 0U;
}

size_t
FrameStreamParser::feed(const uint8_t *pData, size_t len,
                        const std::function<void(const PanelFrame &)> &onFrame)
{
    if (pData == nullptr || len == 0U)
    {
        return 0U;
    }

    size_t emitted = 0U;
    size_t idx     = 0U;

    while (idx < len)
    {
        switch (m_state)
        {
            case State::SyncMagic0:
            {
                if (pData[idx] == static_cast<uint8_t>('V'))
                {
                    m_hdrBuf[0] = pData[idx];
                    m_hdrPos    = 1U;
                    m_state     = State::SyncMagic1;
                }
                else
                {
                    ++m_resyncDrops;
                }
                ++idx;
                break;
            }

            case State::SyncMagic1:
            {
                if (pData[idx] == static_cast<uint8_t>('F'))
                {
                    m_hdrBuf[1] = pData[idx];
                    m_hdrPos    = 2U;
                    m_state     = State::ReadHeaderRest;
                    ++idx;
                }
                else if (pData[idx] == static_cast<uint8_t>('V'))
                {
                    // The previous 'V' was stray; keep this new 'V' as
                    // magic[0].
                    ++m_resyncDrops;
                    m_hdrBuf[0] = pData[idx];
                    m_hdrPos    = 1U;
                    ++idx;
                }
                else
                {
                    m_resyncDrops += 2U;
                    m_hdrPos       = 0U;
                    m_state        = State::SyncMagic0;
                    ++idx;
                }
                break;
            }

            case State::ReadHeaderRest:
            {
                const size_t need = kFrameHeaderSize - m_hdrPos;
                const size_t take = std::min(need, len - idx);
                std::memcpy(m_hdrBuf + m_hdrPos, pData + idx, take);
                m_hdrPos += take;
                idx      += take;

                if (m_hdrPos == kFrameHeaderSize)
                {
                    const auto parsed =
                        parseFrameHeader(m_hdrBuf, kFrameHeaderSize);
                    if (parsed.has_value())
                    {
                        m_curHeader  = *parsed;
                        m_payloadPos = 0U;
                        m_state      = State::ReadPayload;
                    }
                    else
                    {
                        // Header had 'V','F' magic but invalid dimensions;
                        // rescan bytes [1..7] for any embedded 'V','F'
                        // sequence.
                        uint8_t saved[kFrameHeaderSize];
                        std::memcpy(saved, m_hdrBuf, kFrameHeaderSize);
                        ++m_resyncDrops; // Drop saved[0] ('V').
                        m_hdrPos = 0U;
                        m_state  = State::SyncMagic0;
                        rescanHeaderBytes(saved + 1U, kFrameHeaderSize - 1U);
                    }
                }
                break;
            }

            case State::ReadPayload:
            {
                const size_t need = kFramePayloadSize - m_payloadPos;
                const size_t take = std::min(need, len - idx);
                std::memcpy(m_payloadBuf.data() + m_payloadPos, pData + idx,
                            take);
                m_payloadPos += take;
                idx          += take;

                if (m_payloadPos == kFramePayloadSize)
                {
                    m_scratchFrame.header = m_curHeader;
                    for (size_t px = 0U; px < kFramePixelCount; ++px)
                    {
                        const uint16_t lo = m_payloadBuf[px * 2U];
                        const uint16_t hi = m_payloadBuf[(px * 2U) + 1U];
                        m_scratchFrame.pixels[px] = static_cast<uint16_t>(
                            lo | static_cast<uint16_t>(hi << 8U));
                    }
                    ++m_framesDecoded;
                    ++emitted;
                    m_state      = State::SyncMagic0;
                    m_hdrPos     = 0U;
                    m_payloadPos = 0U;

                    if (onFrame)
                    {
                        onFrame(m_scratchFrame);
                    }
                }
                break;
            }
        }
    }

    return emitted;
}

/* ========================================================================== */
/* Private Function Implementations                                           */
/* ========================================================================== */

void FrameStreamParser::rescanHeaderBytes(const uint8_t *pBytes, size_t len)
{
    for (size_t i = 0U; i < len; ++i)
    {
        const uint8_t byte = pBytes[i];
        switch (m_state)
        {
            case State::SyncMagic0:
            {
                if (byte == static_cast<uint8_t>('V'))
                {
                    m_hdrBuf[0] = byte;
                    m_hdrPos    = 1U;
                    m_state     = State::SyncMagic1;
                }
                else
                {
                    ++m_resyncDrops;
                }
                break;
            }

            case State::SyncMagic1:
            {
                if (byte == static_cast<uint8_t>('F'))
                {
                    m_hdrBuf[1] = byte;
                    m_hdrPos    = 2U;
                    m_state     = State::ReadHeaderRest;
                }
                else if (byte == static_cast<uint8_t>('V'))
                {
                    ++m_resyncDrops;
                    m_hdrBuf[0] = byte;
                    m_hdrPos    = 1U;
                }
                else
                {
                    m_resyncDrops += 2U;
                    m_hdrPos       = 0U;
                    m_state        = State::SyncMagic0;
                }
                break;
            }

            case State::ReadHeaderRest:
            {
                m_hdrBuf[m_hdrPos] = byte;
                ++m_hdrPos;
                break;
            }

            case State::ReadPayload: break;
        }
    }
}

} // namespace vso::client_front_panel_sim
