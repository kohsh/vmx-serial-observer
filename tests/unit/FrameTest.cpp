#include <gtest/gtest.h>

#include <vso/protocol/frame.h>

#include <array>
#include <cstdint>
#include <vector>

namespace
{

struct CaptureContext
{
    std::vector<std::vector<uint8_t>> packets;
};

void onFrame(const uint8_t *packet, size_t packetLen, void *userData)
{
    auto *ctx = static_cast<CaptureContext *>(userData);
    ctx->packets.emplace_back(packet, packet + packetLen);
}

std::vector<uint8_t> makeDummyPacket(uint8_t seq, size_t payloadLen)
{
    std::vector<uint8_t> pkt(VSO_HEADER_SIZE + payloadLen);
    pkt[0] = VSO_PROTOCOL_VERSION;
    pkt[1] = static_cast<uint8_t>(VSO_MSG_PING);
    pkt[2] = VSO_FLAG_NONE;
    pkt[3] = seq;
    pkt[4] = static_cast<uint8_t>(payloadLen & 0xFFu);
    pkt[5] = static_cast<uint8_t>((payloadLen >> 8u) & 0xFFu);
    for (size_t i = 0; i < payloadLen; ++i)
    {
        pkt[VSO_HEADER_SIZE + i] = static_cast<uint8_t>((i * 7u) & 0xFFu);
    }
    return pkt;
}

} // namespace

TEST(FrameTest, EncodeDecodeRoundTripSingleByteStreaming)
{
    const auto packet = makeDummyPacket(1u, 12u);

    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t frameLen = 0;
    ASSERT_TRUE(vso_frame_encode(packet.data(), packet.size(), frame.data(), frame.size(), &frameLen));
    ASSERT_GT(frameLen, 0u);
    EXPECT_EQ(frame[frameLen - 1u], VSO_FRAME_DELIMITER);

    vso_frame_decoder_t dec{};
    vso_frame_decoder_init(&dec);
    CaptureContext ctx;

    // Feed 1 byte at a time to stress streaming accumulation.
    for (size_t i = 0; i < frameLen; ++i)
    {
        vso_frame_decoder_feed(&dec, &frame[i], 1u, &onFrame, &ctx);
    }

    EXPECT_EQ(dec.frames_ok, 1u);
    EXPECT_EQ(dec.crc_errors, 0u);
    EXPECT_EQ(dec.cobs_errors, 0u);
    EXPECT_EQ(dec.length_errors, 0u);
    EXPECT_EQ(dec.overflow_errors, 0u);
    ASSERT_EQ(ctx.packets.size(), 1u);
    EXPECT_EQ(ctx.packets[0], packet);
}

TEST(FrameTest, BackToBackFramesAndIdleZeroDelimiters)
{
    const auto pkt1 = makeDummyPacket(10u, 0u);
    const auto pkt2 = makeDummyPacket(11u, VSO_MAX_PAYLOAD_SIZE);

    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> f1{};
    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> f2{};
    size_t f1Len = 0;
    size_t f2Len = 0;

    ASSERT_TRUE(vso_frame_encode(pkt1.data(), pkt1.size(), f1.data(), f1.size(), &f1Len));
    ASSERT_TRUE(vso_frame_encode(pkt2.data(), pkt2.size(), f2.data(), f2.size(), &f2Len));
    ASSERT_LE(f1Len, f1.size());
    ASSERT_LE(f2Len, f2.size());

    std::vector<uint8_t> stream = {0x00, 0x00};
    stream.insert(stream.end(), f1.begin(), f1.begin() + static_cast<ptrdiff_t>(f1Len));
    stream.push_back(0x00);
    stream.insert(stream.end(), f2.begin(), f2.begin() + static_cast<ptrdiff_t>(f2Len));
    stream.push_back(0x00);

    vso_frame_decoder_t dec{};
    vso_frame_decoder_init(&dec);
    CaptureContext ctx;
    vso_frame_decoder_feed(&dec, stream.data(), stream.size(), &onFrame, &ctx);

    EXPECT_EQ(dec.frames_ok, 2u);
    EXPECT_EQ(dec.crc_errors, 0u);
    ASSERT_EQ(ctx.packets.size(), 2u);
    EXPECT_EQ(ctx.packets[0], pkt1);
    EXPECT_EQ(ctx.packets[1], pkt2);
}

TEST(FrameTest, RejectsCorruptedCrcAndRecoversOnNextFrame)
{
    const auto pkt = makeDummyPacket(20u, 8u);

    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> goodFrame{};
    size_t frameLen = 0;
    ASSERT_TRUE(vso_frame_encode(pkt.data(), pkt.size(), goodFrame.data(), goodFrame.size(), &frameLen));

    auto badFrame = goodFrame;
    // Flip a bit in a non-code payload byte without introducing 0x00.
    badFrame[2] ^= 0x01u;
    if (badFrame[2] == 0x00u)
    {
        badFrame[2] = 0x02u;
    }

    vso_frame_decoder_t dec{};
    vso_frame_decoder_init(&dec);
    CaptureContext ctx;

    vso_frame_decoder_feed(&dec, badFrame.data(), frameLen, &onFrame, &ctx);
    vso_frame_decoder_feed(&dec, goodFrame.data(), frameLen, &onFrame, &ctx);

    EXPECT_EQ(dec.crc_errors + dec.cobs_errors, 1u);
    EXPECT_EQ(dec.frames_ok, 1u);
    ASSERT_EQ(ctx.packets.size(), 1u);
    EXPECT_EQ(ctx.packets[0], pkt);
}

TEST(FrameTest, RecoversFromOversizeGarbageBurst)
{
    const auto pkt = makeDummyPacket(30u, 4u);
    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> goodFrame{};
    size_t frameLen = 0;
    ASSERT_TRUE(vso_frame_encode(pkt.data(), pkt.size(), goodFrame.data(), goodFrame.size(), &frameLen));
    ASSERT_LE(frameLen, goodFrame.size());

    std::vector<uint8_t> stream(VSO_MAX_ENCODED_FRAME_SIZE + 100u, 0x55u);
    stream.push_back(VSO_FRAME_DELIMITER);
    stream.insert(stream.end(), goodFrame.begin(), goodFrame.begin() + static_cast<ptrdiff_t>(frameLen));

    vso_frame_decoder_t dec{};
    vso_frame_decoder_init(&dec);
    CaptureContext ctx;
    vso_frame_decoder_feed(&dec, stream.data(), stream.size(), &onFrame, &ctx);

    EXPECT_EQ(dec.overflow_errors, 1u);
    EXPECT_EQ(dec.frames_ok, 1u);
    ASSERT_EQ(ctx.packets.size(), 1u);
    EXPECT_EQ(ctx.packets[0], pkt);
}

TEST(FrameTest, RejectsTooShortEncodedPacket)
{
    // Valid COBS of 4 bytes (< VSO_HEADER_SIZE + VSO_CRC_SIZE)
    const std::array<uint8_t, 6> shortFrame = {0x05, 0x01, 0x02, 0x03, 0x04, 0x00};

    vso_frame_decoder_t dec{};
    vso_frame_decoder_init(&dec);
    CaptureContext ctx;
    vso_frame_decoder_feed(&dec, shortFrame.data(), shortFrame.size(), &onFrame, &ctx);

    EXPECT_EQ(dec.length_errors, 1u);
    EXPECT_EQ(dec.frames_ok, 0u);
    EXPECT_TRUE(ctx.packets.empty());
}
