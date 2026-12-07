/**
 * @file FrameTest.cpp
 * @brief Unit tests for wire_protocol COBS + CRC-16 streaming frame codec.
 */

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <gtest/gtest.h>
#include <vso/wire_protocol/frame.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <array>
#include <cstdint>
#include <vector>

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

namespace
{

struct CaptureContext
{
    std::vector<std::vector<uint8_t>> packets;
};

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

void onFrame(const uint8_t *pPacket, size_t packetLen, void *pUserData)
{
    auto *pCtx = static_cast<CaptureContext *>(pUserData);
    pCtx->packets.emplace_back(pPacket, pPacket + packetLen);
}

std::vector<uint8_t> makeDummyPacket(uint8_t seq, size_t payloadLen)
{
    std::vector<uint8_t> pkt(VSO_HEADER_SIZE + payloadLen);
    pkt[0] = VSO_PROTOCOL_VERSION;
    pkt[1] = static_cast<uint8_t>(VSO_MSG_PING);
    pkt[2] = VSO_FLAG_NONE;
    pkt[3] = seq;
    pkt[4] = static_cast<uint8_t>(payloadLen & 0xFFU);
    pkt[5] = static_cast<uint8_t>((payloadLen >> 8U) & 0xFFU);
    for (size_t i = 0U; i < payloadLen; ++i)
    {
        pkt[VSO_HEADER_SIZE + i] = static_cast<uint8_t>((i * 7U) & 0xFFU);
    }
    return pkt;
}

void expectNoErrors(const vsoFrameDecoder_t &dec)
{
    EXPECT_EQ(dec.crcErrors, 0U);
    EXPECT_EQ(dec.cobsErrors, 0U);
    EXPECT_EQ(dec.lengthErrors, 0U);
    EXPECT_EQ(dec.overflowErrors, 0U);
}

void appendEncodedFrame(std::vector<uint8_t>       &stream,
                        const std::vector<uint8_t> &packet)
{
    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t                                          frameLen = 0U;
    ASSERT_TRUE(vsoFrameEncode(packet.data(), packet.size(), frame.data(),
                               frame.size(), &frameLen));
    ASSERT_LE(frameLen, frame.size());
    for (size_t i = 0U; i < frameLen; ++i)
    {
        stream.push_back(frame[i]);
    }
}

} // namespace

/* ========================================================================== */
/* Tests                                                                      */
/* ========================================================================== */

TEST(FrameTest, EncodeDecodeRoundTripSingleByteStreaming)
{
    const auto packet = makeDummyPacket(1U, 12U);

    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t                                          frameLen = 0U;
    ASSERT_TRUE(vsoFrameEncode(packet.data(), packet.size(), frame.data(),
                               frame.size(), &frameLen));
    ASSERT_GT(frameLen, 0U);
    EXPECT_EQ(frame[frameLen - 1U], VSO_FRAME_DELIMITER);

    vsoFrameDecoder_t dec{};
    vsoFrameDecoderInit(&dec);
    CaptureContext ctx;

    // Feed 1 byte at a time to stress streaming accumulation.
    for (size_t i = 0U; i < frameLen; ++i)
    {
        vsoFrameDecoderFeed(&dec, &frame[i], 1U, &onFrame, &ctx);
    }

    EXPECT_EQ(dec.framesOk, 1U);
    expectNoErrors(dec);
    ASSERT_EQ(ctx.packets.size(), 1U);
    EXPECT_EQ(ctx.packets[0], packet);
}

TEST(FrameTest, BackToBackFramesAndIdleZeroDelimiters)
{
    const auto pkt1 = makeDummyPacket(10U, 0U);
    const auto pkt2 = makeDummyPacket(11U, VSO_MAX_PAYLOAD_SIZE);

    std::vector<uint8_t> stream = {0x00U, 0x00U};
    appendEncodedFrame(stream, pkt1);
    stream.push_back(0x00U);
    appendEncodedFrame(stream, pkt2);
    stream.push_back(0x00U);

    vsoFrameDecoder_t dec{};
    vsoFrameDecoderInit(&dec);
    CaptureContext ctx;
    vsoFrameDecoderFeed(&dec, stream.data(), stream.size(), &onFrame, &ctx);

    EXPECT_EQ(dec.framesOk, 2U);
    EXPECT_EQ(dec.crcErrors, 0U);
    ASSERT_EQ(ctx.packets.size(), 2U);
    EXPECT_EQ(ctx.packets[0], pkt1);
    EXPECT_EQ(ctx.packets[1], pkt2);
}

TEST(FrameTest, RejectsCorruptedCrcAndRecoversOnNextFrame)
{
    const auto pkt = makeDummyPacket(20U, 8U);

    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> goodFrame{};
    size_t                                          frameLen = 0U;
    ASSERT_TRUE(vsoFrameEncode(pkt.data(), pkt.size(), goodFrame.data(),
                               goodFrame.size(), &frameLen));

    auto badFrame = goodFrame;
    // Flip a bit in a non-code payload byte without introducing 0x00.
    badFrame[2] ^= 0x01U;
    if (badFrame[2] == 0x00U)
    {
        badFrame[2] = 0x02U;
    }

    vsoFrameDecoder_t dec{};
    vsoFrameDecoderInit(&dec);
    CaptureContext ctx;

    vsoFrameDecoderFeed(&dec, badFrame.data(), frameLen, &onFrame, &ctx);
    vsoFrameDecoderFeed(&dec, goodFrame.data(), frameLen, &onFrame, &ctx);

    EXPECT_EQ(dec.crcErrors + dec.cobsErrors, 1U);
    EXPECT_EQ(dec.framesOk, 1U);
    ASSERT_EQ(ctx.packets.size(), 1U);
    EXPECT_EQ(ctx.packets[0], pkt);
}

TEST(FrameTest, RecoversFromOversizeGarbageBurst)
{
    const auto pkt = makeDummyPacket(30U, 4U);

    std::vector<uint8_t> stream(VSO_MAX_ENCODED_FRAME_SIZE + 100U, 0x55U);
    stream.push_back(VSO_FRAME_DELIMITER);
    appendEncodedFrame(stream, pkt);

    vsoFrameDecoder_t dec{};
    vsoFrameDecoderInit(&dec);
    CaptureContext ctx;
    vsoFrameDecoderFeed(&dec, stream.data(), stream.size(), &onFrame, &ctx);

    EXPECT_EQ(dec.overflowErrors, 1U);
    EXPECT_EQ(dec.framesOk, 1U);
    ASSERT_EQ(ctx.packets.size(), 1U);
    EXPECT_EQ(ctx.packets[0], pkt);
}

TEST(FrameTest, RejectsTooShortEncodedPacket)
{
    // Valid COBS of 4 bytes (< VSO_HEADER_SIZE + VSO_CRC_SIZE)
    const std::array<uint8_t, 6U> shortFrame = {
        0x05U, 0x01U, 0x02U, 0x03U, 0x04U, 0x00U,
    };

    vsoFrameDecoder_t dec{};
    vsoFrameDecoderInit(&dec);
    CaptureContext ctx;
    vsoFrameDecoderFeed(&dec, shortFrame.data(), shortFrame.size(), &onFrame,
                        &ctx);

    EXPECT_EQ(dec.lengthErrors, 1U);
    EXPECT_EQ(dec.framesOk, 0U);
    EXPECT_TRUE(ctx.packets.empty());
}
