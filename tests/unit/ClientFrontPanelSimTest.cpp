#include <vso/client_front_panel_sim/KnobController.h>
#include <vso/client_front_panel_sim/PanelProtocol.h>
#include <vso/client_front_panel_sim/RenodeBridgeClient.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace
{

using namespace vso::client_front_panel_sim;

std::vector<uint8_t> buildWireFrame(
    bool     led_on,
    uint8_t  backlight_pct,
    uint16_t width,
    uint16_t height,
    uint16_t fill_pixel)
{
    std::vector<uint8_t> out(kFrameHeaderSize + static_cast<size_t>(width) * static_cast<size_t>(height) * 2u, 0u);
    out[0] = static_cast<uint8_t>('V');
    out[1] = static_cast<uint8_t>('F');
    out[2] = led_on ? 1u : 0u;
    out[3] = backlight_pct;
    out[4] = static_cast<uint8_t>(width & 0xFFu);
    out[5] = static_cast<uint8_t>((width >> 8u) & 0xFFu);
    out[6] = static_cast<uint8_t>(height & 0xFFu);
    out[7] = static_cast<uint8_t>((height >> 8u) & 0xFFu);

    const uint8_t lo = static_cast<uint8_t>(fill_pixel & 0xFFu);
    const uint8_t hi = static_cast<uint8_t>((fill_pixel >> 8u) & 0xFFu);
    for (size_t i = kFrameHeaderSize; i + 1u < out.size(); i += 2u)
    {
        out[i]      = lo;
        out[i + 1u] = hi;
    }
    return out;
}

#ifdef _WIN32
using TestSocket = SOCKET;
constexpr TestSocket kInvalidTestSocket = INVALID_SOCKET;
void closeTestSocket(TestSocket s) { if (s != kInvalidTestSocket) ::closesocket(s); }
#else
using TestSocket = int;
constexpr TestSocket kInvalidTestSocket = -1;
void closeTestSocket(TestSocket s) { if (s != kInvalidTestSocket) ::close(s); }
#endif

bool sendAllTest(TestSocket s, const uint8_t *data, size_t len)
{
    size_t sent = 0u;
    while (sent < len)
    {
#ifdef _WIN32
        const int n = ::send(s, reinterpret_cast<const char *>(data + sent), static_cast<int>(len - sent), 0);
#else
        const ssize_t n = ::send(s, data + sent, len - sent, 0);
#endif
        if (n <= 0)
        {
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool recvExactTest(TestSocket s, uint8_t *buf, size_t len)
{
    size_t got = 0u;
    while (got < len)
    {
#ifdef _WIN32
        const int n = ::recv(s, reinterpret_cast<char *>(buf + got), static_cast<int>(len - got), 0);
#else
        const ssize_t n = ::recv(s, buf + got, len - got, 0);
#endif
        if (n <= 0)
        {
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

bool waitUntil(const std::function<bool()> &pred, int timeout_ms = 3000)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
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

} // namespace

TEST(ClientFrontPanelSimTest, CommandEncodingAndBacklightAlpha)
{
    const auto enc_pos = encodeEncoderCmd(2u, 3);
    EXPECT_EQ(enc_pos, (std::array<uint8_t, 4>{ 'E', 2u, 3u, 0u }));

    const auto enc_neg = encodeEncoderCmd(1u, -2);
    EXPECT_EQ(enc_neg, (std::array<uint8_t, 4>{ 'E', 1u, static_cast<uint8_t>(-2), 0u }));

    const auto btn_down = encodeButtonCmd(1u, true);
    EXPECT_EQ(btn_down, (std::array<uint8_t, 4>{ 'B', 1u, 1u, 0u }));

    const auto btn_up = encodeButtonCmd(2u, false);
    EXPECT_EQ(btn_up, (std::array<uint8_t, 4>{ 'B', 2u, 0u, 0u }));

    EXPECT_EQ(backlightOverlayAlpha(100u), 0u);
    EXPECT_EQ(backlightOverlayAlpha(255u), 0u);
    EXPECT_EQ(backlightOverlayAlpha(0u), 255u);
    EXPECT_EQ(backlightOverlayAlpha(50u), 127u);
}

TEST(ClientFrontPanelSimTest, ParseFrameHeaderValidationAndClamping)
{
    const uint8_t valid[8] = {
        'V', 'F', 1u, 140u,
        static_cast<uint8_t>(kLcdWidth & 0xFFu), static_cast<uint8_t>(kLcdWidth >> 8u),
        static_cast<uint8_t>(kLcdHeight & 0xFFu), static_cast<uint8_t>(kLcdHeight >> 8u),
    };
    const auto hdr = parseFrameHeader(valid, sizeof(valid));
    ASSERT_TRUE(hdr.has_value());
    EXPECT_TRUE(hdr->led_on);
    EXPECT_EQ(hdr->backlight_pct, 100u); // Clamped to [0..100]
    EXPECT_EQ(hdr->width, kLcdWidth);
    EXPECT_EQ(hdr->height, kLcdHeight);

    EXPECT_FALSE(parseFrameHeader(nullptr, 8u).has_value());
    EXPECT_FALSE(parseFrameHeader(valid, 7u).has_value());

    uint8_t bad_magic[8];
    std::memcpy(bad_magic, valid, sizeof(valid));
    bad_magic[1] = 'X';
    EXPECT_FALSE(parseFrameHeader(bad_magic, sizeof(bad_magic)).has_value());

    uint8_t bad_dims[8];
    std::memcpy(bad_dims, valid, sizeof(valid));
    bad_dims[4] = 0x00u;
    bad_dims[5] = 0x01u; // 256 != 320
    EXPECT_FALSE(parseFrameHeader(bad_dims, sizeof(bad_dims)).has_value());
}

TEST(ClientFrontPanelSimTest, FrameStreamParserHandlesChunkingAndGarbageResync)
{
    FrameStreamParser parser;

    // Prefix stream with garbage, a false 'V' byte, and an invalid-dimension 'VF' header,
    // followed by two back-to-back valid frames.
    std::vector<uint8_t> stream = { 0x11u, 0x22u, 'V', 'X', 'V', 'V', 'F', 0u, 50u, 0x01u, 0x00u, 0x01u, 0x00u };
    const auto frame1 = buildWireFrame(true, 80u, kLcdWidth, kLcdHeight, 0x1234u);
    const auto frame2 = buildWireFrame(false, 25u, kLcdWidth, kLcdHeight, 0xABCDu);
    stream.insert(stream.end(), frame1.begin(), frame1.end());
    stream.insert(stream.end(), frame2.begin(), frame2.end());

    struct Captured
    {
        FrameHeader header;
        uint16_t    first_px;
        uint16_t    last_px;
    };
    std::vector<Captured> captured;

    // Feed in odd 17-byte chunks across header/payload boundaries.
    for (size_t off = 0u; off < stream.size(); off += 17u)
    {
        const size_t chunk_len = std::min<size_t>(17u, stream.size() - off);
        (void)parser.feed(stream.data() + off, chunk_len, [&](const PanelFrame &f) {
            captured.push_back(Captured{ f.header, f.pixels.front(), f.pixels.back() });
        });
    }

    ASSERT_EQ(captured.size(), 2u);
    EXPECT_EQ(parser.framesDecoded(), 2u);
    EXPECT_GT(parser.resyncDrops(), 0u);

    EXPECT_TRUE(captured[0].header.led_on);
    EXPECT_EQ(captured[0].header.backlight_pct, 80u);
    EXPECT_EQ(captured[0].first_px, 0x1234u);
    EXPECT_EQ(captured[0].last_px, 0x1234u);

    EXPECT_FALSE(captured[1].header.led_on);
    EXPECT_EQ(captured[1].header.backlight_pct, 25u);
    EXPECT_EQ(captured[1].first_px, 0xABCDu);
    EXPECT_EQ(captured[1].last_px, 0xABCDu);
}

TEST(ClientFrontPanelSimTest, KnobControllerWheelDragClickAndLongPress)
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
    ASSERT_EQ(w1.size(), 1u);
    EXPECT_EQ(w1[0], (PanelCommand{ PanelCommand::Kind::Encoder, 1u, -1 }));

    const auto w2 = ctrl.onMouseWheel(k2.cx, k2.cy, 1);
    ASSERT_EQ(w2.size(), 1u);
    EXPECT_EQ(w2[0], (PanelCommand{ PanelCommand::Kind::Encoder, 2u, 1 }));

    // Pure click on K1: press on down, release on up.
    const auto down1 = ctrl.onMouseDown(k1.cx, k1.cy, true, false, 100u);
    ASSERT_EQ(down1.size(), 1u);
    EXPECT_EQ(down1[0], (PanelCommand{ PanelCommand::Kind::Button, 1u, 1 }));
    EXPECT_TRUE(ctrl.knob1().pressed);

    const auto up1 = ctrl.onMouseUp(true);
    ASSERT_EQ(up1.size(), 1u);
    EXPECT_EQ(up1[0], (PanelCommand{ PanelCommand::Kind::Button, 1u, 0 }));
    EXPECT_FALSE(ctrl.knob1().pressed);

    // Click-and-drag upward on K2 cancels button press first and emits positive volume detents.
    const auto down2 = ctrl.onMouseDown(k2.cx, k2.cy, true, false, 200u);
    ASSERT_EQ(down2.size(), 1u);
    EXPECT_EQ(down2[0], (PanelCommand{ PanelCommand::Kind::Button, 2u, 1 }));

    const auto drag2 = ctrl.onMouseMove(k2.cy - (kPixelsPerDetent * 2));
    ASSERT_EQ(drag2.size(), 2u);
    EXPECT_EQ(drag2[0], (PanelCommand{ PanelCommand::Kind::Button, 2u, 0 }));
    EXPECT_EQ(drag2[1], (PanelCommand{ PanelCommand::Kind::Encoder, 2u, 2 }));
    EXPECT_FALSE(ctrl.knob2().pressed);

    // Mouse up after drag-cancelled click does not emit a duplicate button release.
    EXPECT_TRUE(ctrl.onMouseUp(true).empty());

    // Right-click on K1 triggers timed 850 ms long-press released by tick().
    const auto hold = ctrl.onMouseDown(k1.cx, k1.cy, false, true, 1000u);
    ASSERT_EQ(hold.size(), 1u);
    EXPECT_EQ(hold[0], (PanelCommand{ PanelCommand::Kind::Button, 1u, 1 }));
    EXPECT_TRUE(ctrl.isTimedHoldActive());
    EXPECT_TRUE(ctrl.tick(1849u).empty());

    const auto rel = ctrl.tick(1850u);
    ASSERT_EQ(rel.size(), 1u);
    EXPECT_EQ(rel[0], (PanelCommand{ PanelCommand::Kind::Button, 1u, 0 }));
    EXPECT_FALSE(ctrl.isTimedHoldActive());
    EXPECT_FALSE(ctrl.knob1().pressed);
}

TEST(ClientFrontPanelSimTest, RenodeBridgeClientLoopbackRoundTrip)
{
    // Construct client early (also ensures Winsock initialization on Windows).
    // First bind an ephemeral loopback TCP server mimicking VsoFrontPanel.cs.
    RenodeBridgeClient bootstrap("127.0.0.1", 0u);
    (void)bootstrap;

    const TestSocket listen_sock = ::socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_NE(listen_sock, kInvalidTestSocket);

    sockaddr_in bind_addr{};
    bind_addr.sin_family      = AF_INET;
    bind_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind_addr.sin_port        = 0u;
    ASSERT_EQ(::bind(listen_sock, reinterpret_cast<sockaddr *>(&bind_addr), sizeof(bind_addr)), 0);
    ASSERT_EQ(::listen(listen_sock, 1), 0);

    sockaddr_in bound_addr{};
#ifdef _WIN32
    int bound_len = sizeof(bound_addr);
#else
    socklen_t bound_len = sizeof(bound_addr);
#endif
    ASSERT_EQ(::getsockname(listen_sock, reinterpret_cast<sockaddr *>(&bound_addr), &bound_len), 0);
    const uint16_t port = ntohs(bound_addr.sin_port);
    ASSERT_NE(port, 0u);

    std::atomic<bool>              server_ok{ false };
    std::array<uint8_t, 4>         rx_cmd1{};
    std::array<uint8_t, 4>         rx_cmd2{};
    const std::vector<uint8_t>     tx_frame = buildWireFrame(true, 65u, kLcdWidth, kLcdHeight, 0x5A5Au);

    std::thread mock_renode([&]() {
        const TestSocket peer = ::accept(listen_sock, nullptr, nullptr);
        if (peer == kInvalidTestSocket)
        {
            return;
        }
        // Push one complete RGB565 frame in two splits to test streaming over TCP.
        const size_t split = 4096u;
        const bool   ok1   = sendAllTest(peer, tx_frame.data(), split);
        const bool   ok2   = ok1 && sendAllTest(peer, tx_frame.data() + split, tx_frame.size() - split);
        const bool   ok3   = ok2 && recvExactTest(peer, rx_cmd1.data(), rx_cmd1.size());
        const bool   ok4   = ok3 && recvExactTest(peer, rx_cmd2.data(), rx_cmd2.size());
        server_ok.store(ok4);
        closeTestSocket(peer);
    });

    RenodeBridgeClient client("127.0.0.1", port);
    client.start();

    ASSERT_TRUE(waitUntil([&]() { return client.isConnected() && client.frameCount() >= 1u; }));

    PanelSnapshot snap;
    EXPECT_TRUE(client.consumeFrame(snap));
    EXPECT_TRUE(snap.connected);
    EXPECT_TRUE(snap.led_on);
    EXPECT_EQ(snap.backlight_pct, 65u);
    EXPECT_EQ(snap.frame_count, 1u);
    ASSERT_EQ(snap.framebuffer.size(), kFramePixelCount);
    EXPECT_EQ(snap.framebuffer.front(), 0x5A5Au);
    EXPECT_EQ(snap.framebuffer.back(), 0x5A5Au);
    // Second consume without new frames returns false.
    EXPECT_FALSE(client.consumeFrame(snap));

    EXPECT_TRUE(client.sendEncoder(2u, -3));
    EXPECT_TRUE(client.sendButton(1u, true));

    mock_renode.join();
    EXPECT_TRUE(server_ok.load());
    EXPECT_EQ(rx_cmd1, (std::array<uint8_t, 4>{ 'E', 2u, static_cast<uint8_t>(-3), 0u }));
    EXPECT_EQ(rx_cmd2, (std::array<uint8_t, 4>{ 'B', 1u, 1u, 0u }));

    client.stop();
    closeTestSocket(listen_sock);
}
