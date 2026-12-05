/**
 * @file PanelProtocol.h
 * @brief Wire framing, command encoders, and chunk-resilient RGB565 frame parser
 *        for the Renode @c VsoFrontPanel TCP bridge.
 * @ingroup vso_client_front_panel_sim
 */

#ifndef VSO_CLIENT_FRONT_PANEL_SIM_PANEL_PROTOCOL_H
#define VSO_CLIENT_FRONT_PANEL_SIM_PANEL_PROTOCOL_H

#include <vso/client_core/gfx.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace vso::client_front_panel_sim
{

/**
 * @defgroup vso_client_front_panel_sim Client Front-Panel Simulator (C++20)
 * @brief SDL2-independent virtual front-panel core and optional SDL2 GUI for Renode STM32 emulation.
 *
 * Splits the virtual hardware enclosure into a portable, unit-tested C++20 core library
 * (`vso::client_front_panel_sim`) and a thin optional SDL2 desktop application
 * (`client_front_panel_sim`). The core handles `VsoFrontPanel.cs` TCP framing,
 * interactive rotary-knob geometry/drag/long-press mechanics, and threaded loopback
 * communication with Renode.
 * @{
 */

/// Native ST7789VW LCD width in pixels (landscape orientation).
inline constexpr uint16_t kLcdWidth = static_cast<uint16_t>(VSO_UI_WIDTH);

/// Native ST7789VW LCD height in pixels (landscape orientation).
inline constexpr uint16_t kLcdHeight = static_cast<uint16_t>(VSO_UI_HEIGHT);

/// Number of pixels in a full 320x240 RGB565 frame.
inline constexpr size_t kFramePixelCount = static_cast<size_t>(kLcdWidth) * static_cast<size_t>(kLcdHeight);

/// Size in bytes of the `VF` frame header sent by `VsoFrontPanel.cs`.
inline constexpr size_t kFrameHeaderSize = 8u;

/// Size in bytes of the little-endian RGB565 pixel payload.
inline constexpr size_t kFramePayloadSize = kFramePixelCount * sizeof(uint16_t);

/// Total size in bytes of one complete Renode front-panel frame.
inline constexpr size_t kFrameTotalSize = kFrameHeaderSize + kFramePayloadSize;

/// Size in bytes of one host-to-Renode input command packet.
inline constexpr size_t kCommandPacketSize = 4u;

/**
 * @brief Parsed metadata header from a Renode `VsoFrontPanel` frame packet.
 */
struct FrameHeader
{
    bool     led_on        = false; ///< Active-low PC13 onboard LED state (`true` = illuminated).
    uint8_t  backlight_pct = 100u;  ///< Simulated TIM1_CH1 PWM backlight brightness `[0..100]`.
    uint16_t width         = 0u;    ///< Frame width in pixels (must match @ref kLcdWidth).
    uint16_t height        = 0u;    ///< Frame height in pixels (must match @ref kLcdHeight).
};

/**
 * @brief Complete decoded front-panel snapshot pushed by Renode.
 */
struct PanelFrame
{
    FrameHeader           header{}; ///< Decoded LED, backlight, and dimension metadata.
    std::vector<uint16_t> pixels{}; ///< Row-major little-endian RGB565 framebuffer (`kFramePixelCount`).
};

/**
 * @brief Encode a 4-byte rotary-encoder detent injection command (`'E'`, id, detents, 0).
 *
 * @param enc_id  Encoder channel (`1` = K1 NAV on TIM2, `2` = K2 VOL on TIM3).
 * @param detents Signed mechanical detents (`>0` clockwise, `<0` counter-clockwise).
 * @return Fixed 4-byte wire packet for `VsoFrontPanel.cs`.
 */
std::array<uint8_t, kCommandPacketSize> encodeEncoderCmd(uint8_t enc_id, int8_t detents);

/**
 * @brief Encode a 4-byte pushbutton state injection command (`'B'`, id, pressed, 0).
 *
 * @param btn_id  Button channel (`1` = K1 SW on PB1, `2` = K2 SW on PB10).
 * @param pressed `true` to assert the button (active-low in STM32 GPIO), `false` to release.
 * @return Fixed 4-byte wire packet for `VsoFrontPanel.cs`.
 */
std::array<uint8_t, kCommandPacketSize> encodeButtonCmd(uint8_t btn_id, bool pressed);

/**
 * @brief Validate and parse an 8-byte `VsoFrontPanel` frame header.
 *
 * Verifies the `'V'`, `'F'` magic bytes and enforces exact `kLcdWidth` x `kLcdHeight`
 * dimensions. Backlight percentages above 100 are clamped to 100.
 *
 * @param hdr Pointer to header bytes.
 * @param len Available bytes (must be at least @ref kFrameHeaderSize).
 * @return Decoded @ref FrameHeader on success, or `std::nullopt` on invalid magic/dimensions.
 */
std::optional<FrameHeader> parseFrameHeader(const uint8_t *hdr, size_t len);

/**
 * @brief Compute the alpha opacity `[0..255]` of a black overlay simulating PWM backlight dimming.
 *
 * @param backlight_pct Brightness percentage `[0..100]` (values `>100` are treated as `100`).
 * @return `0` at 100% brightness (no dimming) up to `255` at 0% brightness (blackout/sleep).
 */
uint8_t backlightOverlayAlpha(uint8_t backlight_pct);

/**
 * @brief Chunk-resilient streaming parser for `VsoFrontPanel` TCP frame packets.
 *
 * Accepts arbitrary chunk sizes (including 1-byte reads or coalesced multi-frame bursts)
 * and resynchronizes automatically if stray bytes or invalid headers appear on the stream.
 */
class FrameStreamParser
{
public:
    FrameStreamParser();

    /// Clear buffered partial state while preserving cumulative diagnostic counters.
    void reset();

    /**
     * @brief Feed incoming TCP stream bytes and invoke @p on_frame for each complete frame.
     *
     * @param data     Pointer to incoming bytes.
     * @param len      Number of bytes in @p data.
     * @param on_frame Callback invoked synchronously for every decoded @ref PanelFrame.
     * @return Number of complete frames emitted during this call.
     */
    size_t feed(const uint8_t *data, size_t len, const std::function<void(const PanelFrame &)> &on_frame);

    /// Total complete frames decoded across the lifetime of this parser.
    size_t framesDecoded() const { return frames_decoded_; }

    /// Total stray bytes discarded while searching for a valid `'V','F'` header.
    size_t resyncDrops() const { return resync_drops_; }

private:
    enum class State
    {
        SyncMagic0,
        SyncMagic1,
        ReadHeaderRest,
        ReadPayload,
    };

    State        state_          = State::SyncMagic0;
    uint8_t      hdr_buf_[kFrameHeaderSize]{};
    size_t       hdr_pos_        = 0u;
    size_t       payload_pos_    = 0u;
    FrameHeader  cur_header_{};
    std::vector<uint8_t> payload_buf_;
    PanelFrame   scratch_frame_{};
    size_t       frames_decoded_ = 0u;
    size_t       resync_drops_   = 0u;
};

/** @} */

} // namespace vso::client_front_panel_sim

#endif // VSO_CLIENT_FRONT_PANEL_SIM_PANEL_PROTOCOL_H
