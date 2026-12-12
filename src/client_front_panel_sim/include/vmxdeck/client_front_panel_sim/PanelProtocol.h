/**
 * @file PanelProtocol.h
 * @brief Wire framing, command encoders, and chunk-resilient RGB565 frame
 * parser for the Renode @c VmxDeckFrontPanel TCP bridge.
 * @ingroup vmxdeck_client_front_panel_sim
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/board/spec.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace vmxdeck::client_front_panel_sim
{

/**
 * @defgroup vmxdeck_client_front_panel_sim Client Front-Panel Simulator (C++20)
 * @brief SDL2-independent virtual front-panel core and optional SDL2 GUI for
 * Renode STM32 emulation.
 *
 * Splits the virtual hardware enclosure into a portable, unit-tested C++20 core
 * library (`vmxdeck::client_front_panel_sim`) and a thin optional SDL2 desktop
 * application (`client_front_panel_sim`). The core handles `VmxDeckFrontPanel.cs`
 * TCP framing, interactive rotary-knob geometry/drag/long-press mechanics, and
 * threaded loopback communication with Renode.
 * @{
 */

/// LCD width in pixels, from the active board's @ref VMXDECK_BOARD_DISPLAY_WIDTH.
inline constexpr uint16_t kLcdWidth = VMXDECK_BOARD_DISPLAY_WIDTH;

/// LCD height in pixels, from the active board's
/// @ref VMXDECK_BOARD_DISPLAY_HEIGHT.
inline constexpr uint16_t kLcdHeight = VMXDECK_BOARD_DISPLAY_HEIGHT;

/// Number of pixels in one full RGB565 frame.
inline constexpr size_t kFramePixelCount =
    static_cast<size_t>(kLcdWidth) * static_cast<size_t>(kLcdHeight);

/// Size in bytes of the `VF` frame header sent by `VmxDeckFrontPanel.cs`.
inline constexpr size_t kFrameHeaderSize = 8U;

/// Size in bytes of the little-endian RGB565 pixel payload.
inline constexpr size_t kFramePayloadSize = kFramePixelCount * sizeof(uint16_t);

/// Total size in bytes of one complete Renode front-panel frame.
inline constexpr size_t kFrameTotalSize = kFrameHeaderSize + kFramePayloadSize;

/// Size in bytes of one host-to-Renode input command packet.
inline constexpr size_t kCommandPacketSize = 4U;

/**
 * @brief Parsed metadata header from a Renode `VmxDeckFrontPanel` frame packet.
 */
struct FrameHeader
{
    bool bLedOn =
        false; ///< Active-low PC13 onboard LED state (`true` = illuminated).
    uint8_t backlightPct =
        100U; ///< Simulated TIM2_CH2 PWM backlight brightness `[0..100]`.
    uint16_t width  = 0U; ///< Frame width in pixels.
    uint16_t height = 0U; ///< Frame height in pixels.
};

/**
 * @brief Complete decoded front-panel snapshot pushed by Renode.
 */
struct PanelFrame
{
    FrameHeader header{}; ///< Decoded LED, backlight, and dimension metadata.
    std::vector<uint16_t>
        pixels; ///< Row-major RGB565 framebuffer (`width * height` pixels).
};

/**
 * @brief Encode a 4-byte rotary-encoder detent injection command (`'E'`, id,
 * detents, 0).
 *
 * @param encId   Encoder channel (`1` = K1 NAV on TIM4, `2` = K2 VOL on TIM3).
 * @param detents Signed mechanical detents (`>0` clockwise, `<0`
 *                counter-clockwise).
 * @return Fixed 4-byte wire packet for `VmxDeckFrontPanel.cs`.
 */
std::array<uint8_t, kCommandPacketSize>
encodeEncoderCmd(uint8_t encId, int8_t detents);

/**
 * @brief Encode a 4-byte pushbutton state injection command (`'B'`, id,
 * pressed, 0).
 *
 * @param btnId    Button channel (`1` = K1 SW on PB8, `2` = K2 SW on PB3).
 * @param bPressed `true` to assert the button (active-low in STM32 GPIO),
 *                 `false` to release.
 * @return Fixed 4-byte wire packet for `VmxDeckFrontPanel.cs`.
 */
std::array<uint8_t, kCommandPacketSize>
encodeButtonCmd(uint8_t btnId, bool bPressed);

/**
 * @brief Validate and parse an 8-byte `VmxDeckFrontPanel` frame header.
 *
 * Verifies the `'V'`, `'F'` magic bytes and that the advertised dimensions
 * are exactly @p expectedWidth x @p expectedHeight. Backlight percentages
 * above 100 are clamped to 100.
 *
 * @param pHdr           Pointer to header bytes.
 * @param len            Available bytes (must be at least
 *                       @ref kFrameHeaderSize).
 * @param expectedWidth  Panel width the caller renders (default: the board's
 *                       @ref kLcdWidth).
 * @param expectedHeight Panel height the caller renders (default: the
 *                       board's @ref kLcdHeight).
 * @return Decoded @ref FrameHeader on success, or `std::nullopt` on invalid
 * magic/dimensions.
 */
std::optional<FrameHeader> parseFrameHeader(
    const uint8_t *pHdr,
    size_t         len,
    uint16_t       expectedWidth  = kLcdWidth,
    uint16_t       expectedHeight = kLcdHeight
);

/**
 * @brief Compute the alpha opacity `[0..255]` of a black overlay simulating PWM
 * backlight dimming.
 *
 * @param backlightPct Brightness percentage `[0..100]` (values `>100` are
 *                     treated as `100`).
 * @return `0` at 100% brightness (no dimming) up to `255` at 0% brightness
 * (blackout/sleep).
 */
uint8_t backlightOverlayAlpha(uint8_t backlightPct);

/**
 * @brief Chunk-resilient streaming parser for `VmxDeckFrontPanel` TCP frame
 * packets.
 *
 * Accepts arbitrary chunk sizes (including 1-byte reads or coalesced
 * multi-frame bursts) and resynchronizes automatically if stray bytes or
 * invalid headers appear on the stream. Frames whose header advertises a size
 * other than the one the parser was built for are dropped as invalid.
 */
class FrameStreamParser
{
  public:
    /// Build a parser for @p width x @p height frames (default: the board's
    /// panel, @ref kLcdWidth x @ref kLcdHeight).
    explicit FrameStreamParser(
        uint16_t width  = kLcdWidth,
        uint16_t height = kLcdHeight
    );

    /// Frame width this parser accepts.
    [[nodiscard]] uint16_t width() const
    {
        return m_width;
    }

    /// Frame height this parser accepts.
    [[nodiscard]] uint16_t height() const
    {
        return m_height;
    }

    /// Clear buffered partial state while preserving cumulative diagnostic
    /// counters.
    void reset();

    /**
     * @brief Feed incoming TCP stream bytes and invoke @p onFrame for each
     * complete frame.
     *
     * @param pData   Pointer to incoming bytes.
     * @param len     Number of bytes in @p pData.
     * @param onFrame Callback invoked synchronously for every decoded @ref
     *                PanelFrame.
     * @return Number of complete frames emitted during this call.
     */
    size_t feed(
        const uint8_t                                 *pData,
        size_t                                         len,
        const std::function<void(const PanelFrame &)> &onFrame
    );

    /// Total complete frames decoded across the lifetime of this parser.
    [[nodiscard]] size_t framesDecoded() const
    {
        return m_framesDecoded;
    }

    /// Total stray bytes discarded while searching for a valid `'V','F'`
    /// header.
    [[nodiscard]] size_t resyncDrops() const
    {
        return m_resyncDrops;
    }

  private:
    enum class State : uint8_t
    {
        SyncMagic0,
        SyncMagic1,
        ReadHeaderRest,
        ReadPayload,
    };

    void rescanHeaderBytes(const uint8_t *pBytes, size_t len);

    uint16_t             m_width;
    uint16_t             m_height;
    size_t               m_pixelCount;
    State                m_state = State::SyncMagic0;
    uint8_t              m_hdrBuf[kFrameHeaderSize]{};
    size_t               m_hdrPos     = 0U;
    size_t               m_payloadPos = 0U;
    FrameHeader          m_curHeader{};
    std::vector<uint8_t> m_payloadBuf;
    PanelFrame           m_scratchFrame;
    size_t               m_framesDecoded = 0U;
    size_t               m_resyncDrops   = 0U;
};

/** @} */

} // namespace vmxdeck::client_front_panel_sim
