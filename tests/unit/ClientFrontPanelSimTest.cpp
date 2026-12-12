/**
 * @file ClientFrontPanelSimTest.cpp
 * @brief Unit tests for `vmxdeck::client_front_panel_sim` protocol, knob input,
 *        and Renode bridge client.
 */

/* ==== Application Includes ================================================ */
#include "TestSocket.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/client_front_panel_sim/KnobController.h>
#include <vmxdeck/client_front_panel_sim/PanelLayout.h>
#include <vmxdeck/client_front_panel_sim/PanelProtocol.h>
#include <vmxdeck/client_front_panel_sim/RenodeBridgeClient.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <thread>
#include <vector>

namespace
{

using namespace vmxdeck::client_front_panel_sim;

/* ==== Internal Types ====================================================== */

using vmxdeck::test_support::TestSocket;

struct CapturedFrame
{
    FrameHeader header;
    uint16_t    firstPx;
    uint16_t    lastPx;
};

/* ==== Forward Declarations ================================================ */

std::vector<uint8_t> buildWireFrame(
    bool     bLedOn,
    uint8_t  backlightPct,
    uint16_t width,
    uint16_t height,
    uint16_t fillPixel
);
bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 3000);
void verifyCapturedFrames(
    const FrameStreamParser          &parser,
    const std::vector<CapturedFrame> &captured
);
void verifyLoopbackSnapshot(RenodeBridgeClient &client);

/* ==== Static Function Implementations ===================================== */

std::vector<uint8_t>
buildWireFrame
(
    bool     bLedOn,
    uint8_t  backlightPct,
    uint16_t width,
    uint16_t height,
    uint16_t fillPixel
)
{
    const size_t payloadBytes =
        static_cast<size_t>(width) * static_cast<size_t>(height) * 2U;
    std::vector<uint8_t> out(kFrameHeaderSize + payloadBytes, 0U);
    out[0] = static_cast<uint8_t>('V');
    out[1] = static_cast<uint8_t>('F');
    out[2] = bLedOn ? 1U : 0U;
    out[3] = backlightPct;
    out[4] = static_cast<uint8_t>(static_cast<unsigned int>(width) & 0xFFU);
    out[5] =
        static_cast<uint8_t>((static_cast<unsigned int>(width) >> 8U) & 0xFFU);
    out[6] = static_cast<uint8_t>(static_cast<unsigned int>(height) & 0xFFU);
    out[7] =
        static_cast<uint8_t>((static_cast<unsigned int>(height) >> 8U) & 0xFFU);

    const auto lo =
        static_cast<uint8_t>(static_cast<unsigned int>(fillPixel) & 0xFFU);
    const auto hi = static_cast<uint8_t>(
        (static_cast<unsigned int>(fillPixel) >> 8U) & 0xFFU
    );
    for (size_t i = kFrameHeaderSize; i + 1U < out.size(); i += 2U)
    {
        out[i]      = lo;
        out[i + 1U] = hi;
    }
    return out;
}

bool
waitUntil
(
    const std::function<bool()> &pred,
    int                          timeoutMs
)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (pred())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

void
verifyCapturedFrames
(
    const FrameStreamParser          &parser,
    const std::vector<CapturedFrame> &captured
)
{
    ASSERT_EQ(captured.size(), 2U);
    EXPECT_EQ(parser.framesDecoded(), 2U);
    EXPECT_GT(parser.resyncDrops(), 0U);

    EXPECT_TRUE(captured[0].header.bLedOn);
    EXPECT_EQ(captured[0].header.backlightPct, 80U);
    EXPECT_EQ(captured[0].firstPx, 0x1234U);
    EXPECT_EQ(captured[0].lastPx, 0x1234U);

    EXPECT_FALSE(captured[1].header.bLedOn);
    EXPECT_EQ(captured[1].header.backlightPct, 25U);
    EXPECT_EQ(captured[1].firstPx, 0xABCDU);
    EXPECT_EQ(captured[1].lastPx, 0xABCDU);
}

void
verifyLoopbackSnapshot
(
    RenodeBridgeClient &client
)
{
    PanelSnapshot snap;
    EXPECT_TRUE(client.consumeFrame(snap));
    EXPECT_TRUE(snap.bConnected);
    EXPECT_TRUE(snap.bLedOn);
    EXPECT_EQ(snap.backlightPct, 65U);
    EXPECT_EQ(snap.frameCount, 1U);
    ASSERT_EQ(snap.framebuffer.size(), kFramePixelCount);
    EXPECT_EQ(snap.framebuffer.front(), 0x5A5AU);
    EXPECT_EQ(snap.framebuffer.back(), 0x5A5AU);
    // Second consume without new frames returns false.
    EXPECT_FALSE(client.consumeFrame(snap));
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    ClientFrontPanelSimTest,
    CommandEncodingAndBacklightAlpha
)
{
    const auto encPos = encodeEncoderCmd(2U, 3);
    EXPECT_EQ(encPos, (std::array<uint8_t, 4>{'E', 2U, 3U, 0U}));

    const auto encNeg = encodeEncoderCmd(1U, -2);
    EXPECT_EQ(
        encNeg, (std::array<uint8_t, 4>{'E', 1U, static_cast<uint8_t>(-2), 0U})
    );

    const auto btnDown = encodeButtonCmd(1U, true);
    EXPECT_EQ(btnDown, (std::array<uint8_t, 4>{'B', 1U, 1U, 0U}));

    const auto btnUp = encodeButtonCmd(2U, false);
    EXPECT_EQ(btnUp, (std::array<uint8_t, 4>{'B', 2U, 0U, 0U}));

    EXPECT_EQ(backlightOverlayAlpha(100U), 0U);
    EXPECT_EQ(backlightOverlayAlpha(255U), 0U);
    EXPECT_EQ(backlightOverlayAlpha(0U), 255U);
    EXPECT_EQ(backlightOverlayAlpha(50U), 127U);
}

TEST(
    ClientFrontPanelSimTest,
    ParseFrameHeaderValidationAndClamping
)
{
    const uint8_t valid[8] = {
        'V',
        'F',
        1U,
        140U,
        static_cast<uint8_t>(kLcdWidth & 0xFFU),
        static_cast<uint8_t>(kLcdWidth >> 8U),
        static_cast<uint8_t>(kLcdHeight & 0xFFU),
        static_cast<uint8_t>(kLcdHeight >> 8U),
    };
    const auto hdr = parseFrameHeader(valid, sizeof(valid));
    ASSERT_TRUE(hdr.has_value());
    EXPECT_TRUE(hdr->bLedOn);
    EXPECT_EQ(hdr->backlightPct, 100U); // Clamped to [0..100]
    EXPECT_EQ(hdr->width, kLcdWidth);
    EXPECT_EQ(hdr->height, kLcdHeight);

    EXPECT_FALSE(parseFrameHeader(nullptr, 8U).has_value());
    EXPECT_FALSE(parseFrameHeader(valid, 7U).has_value());

    uint8_t badMagic[8];
    std::memcpy(badMagic, valid, sizeof(valid));
    badMagic[1] = 'X';
    EXPECT_FALSE(parseFrameHeader(badMagic, sizeof(badMagic)).has_value());

    uint8_t badDims[8];
    std::memcpy(badDims, valid, sizeof(valid));
    badDims[4] = 0x00U;
    badDims[5] = 0x01U; // 256 != 320
    EXPECT_FALSE(parseFrameHeader(badDims, sizeof(badDims)).has_value());
}

TEST(
    ClientFrontPanelSimTest,
    FrameStreamParserHandlesChunkingAndGarbageResync
)
{
    FrameStreamParser parser;

    // Prefix stream with garbage, a false 'V' byte, and an invalid-dimension
    // 'VF' header, followed by two back-to-back valid frames.
    std::vector<uint8_t> stream = {
        0x11U, 0x22U, 'V',   'X',   'V',   'V',   'F',
        0U,    50U,   0x01U, 0x00U, 0x01U, 0x00U,
    };
    const auto frame1 =
        buildWireFrame(true, 80U, kLcdWidth, kLcdHeight, 0x1234U);
    const auto frame2 =
        buildWireFrame(false, 25U, kLcdWidth, kLcdHeight, 0xABCDU);
    stream.insert(stream.end(), frame1.begin(), frame1.end());
    stream.insert(stream.end(), frame2.begin(), frame2.end());

    std::vector<CapturedFrame> captured;

    // Feed in odd 17-byte chunks across header/payload boundaries.
    for (size_t off = 0U; off < stream.size(); off += 17U)
    {
        const size_t chunkLen = std::min<size_t>(17U, stream.size() - off);
        (void)parser.feed(
            stream.data() + off, chunkLen,
            [&captured](const PanelFrame &f)
            {
                captured.push_back(
                    CapturedFrame{
                        .header  = f.header,
                        .firstPx = f.pixels.front(),
                        .lastPx  = f.pixels.back(),
                    }
                );
            }
        );
    }

    verifyCapturedFrames(parser, captured);
}

TEST(
    ClientFrontPanelSimTest,
    FrameStreamParserFollowsTheConfiguredPanelSize
)
{
    // A 480x320 panel: a parser built for it decodes the frame...
    const std::vector<uint8_t> wide =
        buildWireFrame(true, 70U, 480U, 320U, 0xBEEFU);
    FrameStreamParser wideParser(480U, 320U);
    EXPECT_EQ(wideParser.width(), 480U);
    EXPECT_EQ(wideParser.height(), 320U);

    std::vector<PanelFrame> frames;
    EXPECT_EQ(
        wideParser.feed(
            wide.data(), wide.size(),
            [&frames](const PanelFrame &f) { frames.push_back(f); }
        ),
        1U
    );
    ASSERT_EQ(frames.size(), 1U);
    EXPECT_EQ(frames[0].header.width, 480U);
    EXPECT_EQ(frames[0].header.height, 320U);
    ASSERT_EQ(frames[0].pixels.size(), 480U * 320U);
    EXPECT_EQ(frames[0].pixels.front(), 0xBEEFU);
    EXPECT_EQ(frames[0].pixels.back(), 0xBEEFU);

    // ...the board-sized default parser rejects it as a size mismatch...
    FrameStreamParser boardParser;
    EXPECT_EQ(boardParser.width(), kLcdWidth);
    EXPECT_EQ(boardParser.height(), kLcdHeight);
    EXPECT_EQ(boardParser.feed(wide.data(), wide.size(), nullptr), 0U);
    EXPECT_GT(boardParser.resyncDrops(), 0U);

    // ...and parseFrameHeader() checks against the size it is given.
    EXPECT_FALSE(parseFrameHeader(wide.data(), wide.size()).has_value());
    EXPECT_TRUE(
        parseFrameHeader(wide.data(), wide.size(), 480U, 320U).has_value()
    );
}

TEST(
    ClientFrontPanelSimTest,
    PanelLayoutMatchesTheReferenceEnclosure
)
{
    // 320x240 at 2x is the original 700x692 enclosure.
    const PanelLayout ref = computePanelLayout(320U, 240U);
    EXPECT_EQ(ref.scale, 2);
    EXPECT_EQ(ref.windowW, 700);
    EXPECT_EQ(ref.windowH, 692);
    EXPECT_EQ(ref.lcd.x, 30);
    EXPECT_EQ(ref.lcd.y, 36);
    EXPECT_EQ(ref.lcd.w, 640);
    EXPECT_EQ(ref.lcd.h, 480);
    EXPECT_EQ(ref.knobY, 586);
    EXPECT_EQ(ref.knob1X, 185);
    EXPECT_EQ(ref.knob2X, 515);

    // The default controller places its knobs for the board's panel.
    const PanelLayout board = computePanelLayout(kLcdWidth, kLcdHeight);
    const FrontPanelInputController ctrl;
    EXPECT_EQ(ctrl.knob1().cx, board.knob1X);
    EXPECT_EQ(ctrl.knob2().cx, board.knob2X);
    EXPECT_EQ(ctrl.knob1().cy, board.knobY);
    EXPECT_EQ(ctrl.knob2().cy, board.knobY);
}

TEST(
    ClientFrontPanelSimTest,
    PanelLayoutGrowsWithTheLcd
)
{
    struct Case
    {
        uint16_t w;
        uint16_t h;
        int      scale;
    };
    for (const Case &c : {
             Case{.w = 240U, .h = 240U, .scale = 2},
             Case{.w = 400U, .h = 300U, .scale = 2},
             Case{.w = 480U, .h = 320U, .scale = 1},
             Case{.w = 800U, .h = 480U, .scale = 1},
         })
    {
        const PanelLayout lay = computePanelLayout(c.w, c.h);
        SCOPED_TRACE(testing::Message() << c.w << "x" << c.h);
        EXPECT_EQ(lay.scale, c.scale);
        EXPECT_EQ(lay.lcd.w, c.w * c.scale);
        EXPECT_EQ(lay.lcd.h, c.h * c.scale);

        // LCD centred with at least 30 px either side, inside the window.
        EXPECT_GE(lay.lcd.x, 30);
        EXPECT_EQ(lay.lcd.x, lay.windowW - (lay.lcd.x + lay.lcd.w));
        EXPECT_GE(lay.windowW, 700);

        // Knobs below the LCD, apart, and fully inside the window.
        const int r = 42 + kKnobHitPadding;
        EXPECT_GT(lay.knobY - r, lay.lcd.y + lay.lcd.h);
        EXPECT_LT(lay.knobY + r, lay.windowH);
        EXPECT_LT(lay.knob1X + r, lay.knob2X - r);
        EXPECT_GE(lay.knob1X - r, 0);
        EXPECT_LE(lay.knob2X + r, lay.windowW);
    }
}

TEST(
    ClientFrontPanelSimTest,
    KnobControllerWheelDragClickAndLongPress
)
{
    FrontPanelInputController ctrl;
    const KnobWidget          k1 = ctrl.knob1();
    const KnobWidget          k2 = ctrl.knob2();

    // Hit testing inside vs outside padded radius.
    EXPECT_TRUE(hitKnob(k1, k1.cx, k1.cy));
    EXPECT_TRUE(hitKnob(k1, k1.cx + k1.radius + kKnobHitPadding, k1.cy));
    EXPECT_FALSE(hitKnob(k1, k1.cx + k1.radius + kKnobHitPadding + 1, k1.cy));

    // Wheel up on K1 -> navigate up (-1); wheel up on K2 -> volume up (+1).
    const auto w1 = ctrl.onMouseWheel(k1.cx, k1.cy, 1);
    ASSERT_EQ(w1.size(), 1U);
    EXPECT_EQ(w1[0], (PanelCommand{PanelCommand::Kind::Encoder, 1U, -1}));

    const auto w2 = ctrl.onMouseWheel(k2.cx, k2.cy, 1);
    ASSERT_EQ(w2.size(), 1U);
    EXPECT_EQ(w2[0], (PanelCommand{PanelCommand::Kind::Encoder, 2U, 1}));

    // Pure click on K1: press on down, release on up.
    const auto down1 = ctrl.onMouseDown(k1.cx, k1.cy, true, false, 100U);
    ASSERT_EQ(down1.size(), 1U);
    EXPECT_EQ(down1[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 1}));
    EXPECT_TRUE(ctrl.knob1().bPressed);

    const auto up1 = ctrl.onMouseUp(true);
    ASSERT_EQ(up1.size(), 1U);
    EXPECT_EQ(up1[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 0}));
    EXPECT_FALSE(ctrl.knob1().bPressed);

    // Click-and-drag upward on K2 cancels button press first and emits
    // positive volume detents.
    const auto down2 = ctrl.onMouseDown(k2.cx, k2.cy, true, false, 200U);
    ASSERT_EQ(down2.size(), 1U);
    EXPECT_EQ(down2[0], (PanelCommand{PanelCommand::Kind::Button, 2U, 1}));

    const auto drag2 = ctrl.onMouseMove(k2.cy - (kPixelsPerDetent * 2));
    ASSERT_EQ(drag2.size(), 2U);
    EXPECT_EQ(drag2[0], (PanelCommand{PanelCommand::Kind::Button, 2U, 0}));
    EXPECT_EQ(drag2[1], (PanelCommand{PanelCommand::Kind::Encoder, 2U, 2}));
    EXPECT_FALSE(ctrl.knob2().bPressed);

    // Mouse up after drag-cancelled click does not emit a duplicate button
    // release.
    EXPECT_TRUE(ctrl.onMouseUp(true).empty());

    // Right-click on K1 triggers timed 850 ms long-press released by tick().
    const auto hold = ctrl.onMouseDown(k1.cx, k1.cy, false, true, 1000U);
    ASSERT_EQ(hold.size(), 1U);
    EXPECT_EQ(hold[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 1}));
    EXPECT_TRUE(ctrl.isTimedHoldActive());
    EXPECT_TRUE(ctrl.tick(1849U).empty());

    const auto rel = ctrl.tick(1850U);
    ASSERT_EQ(rel.size(), 1U);
    EXPECT_EQ(rel[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 0}));
    EXPECT_FALSE(ctrl.isTimedHoldActive());
    EXPECT_FALSE(ctrl.knob1().bPressed);

    // Direct setButton() + invalid channel guard.
    const auto btnDown = ctrl.setButton(1U, true);
    ASSERT_EQ(btnDown.size(), 1U);
    EXPECT_EQ(btnDown[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 1}));
    EXPECT_TRUE(ctrl.knob1().bPressed);

    const auto btnUp = ctrl.setButton(1U, false);
    ASSERT_EQ(btnUp.size(), 1U);
    EXPECT_EQ(btnUp[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 0}));
    EXPECT_FALSE(ctrl.knob1().bPressed);
    EXPECT_TRUE(ctrl.setButton(9U, true).empty());

    // Custom geometry constructor preserves caller-specified knob centers.
    KnobWidget customK1{};
    customK1.id = 1U;
    customK1.cx = 111;
    customK1.cy = 222;
    KnobWidget customK2{};
    customK2.id = 2U;
    customK2.cx = 333;
    customK2.cy = 444;
    const FrontPanelInputController customCtrl(customK1, customK2);
    EXPECT_EQ(customCtrl.knob1().cx, 111);
    EXPECT_EQ(customCtrl.knob2().cy, 444);
}

TEST(
    ClientFrontPanelSimTest,
    RenodeBridgeClientLoopbackRoundTrip
)
{
    // Bind an ephemeral loopback TCP server mimicking VmxDeckFrontPanel.cs.
    uint16_t         port     = 0U;
    const TestSocket listener = TestSocket::listenLoopback(port);
    ASSERT_TRUE(listener.isValid());

    std::atomic<bool>          bServerOk{false};
    std::array<uint8_t, 4>     rxCmd1{};
    std::array<uint8_t, 4>     rxCmd2{};
    std::array<uint8_t, 4>     rxCmd3{};
    std::array<uint8_t, 4>     rxCmd4{};
    const std::vector<uint8_t> txFrame =
        buildWireFrame(true, 65U, kLcdWidth, kLcdHeight, 0x5A5AU);

    std::thread mockRenode(
        [&listener, &txFrame, &rxCmd1, &rxCmd2, &rxCmd3, &rxCmd4, &bServerOk]
        {
            const TestSocket peer = listener.accept();
            if (!peer.isValid())
            {
                return;
            }
            // Push one complete RGB565 frame in two splits to test streaming
            // over TCP.
            const size_t                   split = 4096U;
            const std::span<const uint8_t> frame(txFrame);
            const bool bOk1 = peer.sendAll(frame.first(split));
            const bool bOk2 = bOk1 && peer.sendAll(frame.subspan(split));
            const bool bOk3 = bOk2 && peer.recvExact(rxCmd1);
            const bool bOk4 = bOk3 && peer.recvExact(rxCmd2);
            const bool bOk5 = bOk4 && peer.recvExact(rxCmd3);
            const bool bOk6 = bOk5 && peer.recvExact(rxCmd4);
            bServerOk.store(bOk6);
        }
    );

    RenodeBridgeClient client("127.0.0.1", port);
    client.start();

    ASSERT_TRUE(waitUntil(
        [&client] { return client.isConnected() && client.frameCount() >= 1U; }
    ));

    const PanelSnapshot directSnap = client.snapshot();
    EXPECT_TRUE(directSnap.bConnected);
    EXPECT_GE(directSnap.frameCount, 1U);
    EXPECT_EQ(directSnap.backlightPct, 65U);

    verifyLoopbackSnapshot(client);

    EXPECT_TRUE(client.sendEncoder(2U, -3));
    EXPECT_TRUE(client.sendButton(1U, true));
    EXPECT_TRUE(
        client.sendCommand(PanelCommand{PanelCommand::Kind::Encoder, 1U, 1})
    );
    EXPECT_TRUE(
        client.sendCommand(PanelCommand{PanelCommand::Kind::Button, 2U, 0})
    );

    mockRenode.join();
    EXPECT_TRUE(bServerOk.load());
    EXPECT_EQ(
        rxCmd1, (std::array<uint8_t, 4>{'E', 2U, static_cast<uint8_t>(-3), 0U})
    );
    EXPECT_EQ(rxCmd2, (std::array<uint8_t, 4>{'B', 1U, 1U, 0U}));
    EXPECT_EQ(rxCmd3, (std::array<uint8_t, 4>{'E', 1U, 1U, 0U}));
    EXPECT_EQ(rxCmd4, (std::array<uint8_t, 4>{'B', 2U, 0U, 0U}));

    client.stop();
}
