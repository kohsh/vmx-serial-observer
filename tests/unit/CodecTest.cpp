/**
 * @file CodecTest.cpp
 * @brief Unit tests for wire_protocol packet serialization, deserialization,
 *        UQ1.15 fixed-point conversion, and UTF-8 name truncation.
 */

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <gtest/gtest.h>
#include <vso/wire_protocol/codec.h>
#include <vso/wire_protocol/frame.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

vsoMessage_t roundTripViaFrame(const vsoMessage_t &input)
{
    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t                                          frameLen = 0U;
    EXPECT_EQ(vsoEncodeMessage(&input, frame.data(), frame.size(), &frameLen),
              VSO_STATUS_OK);

    struct RxState
    {
        vsoMessage_t msg{};
        vsoStatus_t  status = VSO_STATUS_ERR_BAD_PAYLOAD;
        size_t       count  = 0U;
    } rx;

    vsoFrameDecoder_t dec{};
    vsoFrameDecoderInit(&dec);

    vsoFrameDecoderFeed(
        &dec, frame.data(), frameLen,
        [](const uint8_t *pPkt, size_t pktLen, void *pUd)
        {
            auto *pSt   = static_cast<RxState *>(pUd);
            pSt->status = vsoDecodePacket(pPkt, pktLen, &pSt->msg);
            pSt->count++;
        },
        &rx);

    EXPECT_EQ(dec.framesOk, 1U);
    EXPECT_EQ(rx.count, 1U);
    EXPECT_EQ(rx.status, VSO_STATUS_OK);
    return rx.msg;
}

void verifyUq115Clamping()
{
    EXPECT_EQ(vsoUq115FromFloat(0.0F), VSO_UQ1_15_ZERO);
    EXPECT_EQ(vsoUq115FromFloat(0.5F), static_cast<vsoUq115_t>(16384U));
    EXPECT_EQ(vsoUq115FromFloat(1.0F), VSO_UQ1_15_ONE);

    // Out-of-range and NaN clamping
    EXPECT_EQ(vsoUq115FromFloat(-0.25F), VSO_UQ1_15_ZERO);
    EXPECT_EQ(vsoUq115FromFloat(1.5F), VSO_UQ1_15_ONE);
    EXPECT_EQ(vsoUq115FromFloat(std::numeric_limits<float>::quiet_NaN()),
              VSO_UQ1_15_ZERO);
    EXPECT_EQ(vsoUq115FromFloat(-std::numeric_limits<float>::infinity()),
              VSO_UQ1_15_ZERO);
    EXPECT_EQ(vsoUq115FromFloat(std::numeric_limits<float>::infinity()),
              VSO_UQ1_15_ONE);
}

void verifyUq115FloatRoundTrip()
{
    // Exact round-trip at endpoints and 0.5
    EXPECT_FLOAT_EQ(vsoUq115ToFloat(VSO_UQ1_15_ZERO), 0.0F);
    EXPECT_FLOAT_EQ(vsoUq115ToFloat(16384U), 0.5F);
    EXPECT_FLOAT_EQ(vsoUq115ToFloat(VSO_UQ1_15_ONE), 1.0F);
    EXPECT_FLOAT_EQ(vsoUq115ToFloat(0xFFFFU), 1.0F);

    // Precision check: worst-case quantization error <= 0.5 LSB = 1/65536
    for (int i = 0; i <= 1000; ++i)
    {
        const float f  = static_cast<float>(i) / 1000.0F;
        const float rt = vsoUq115ToFloat(vsoUq115FromFloat(f));
        EXPECT_NEAR(rt, f, (1.0F / 65536.0F) + 1e-6F);
    }
}

void verifyHelloMessagesRoundTrip()
{
    {
        vsoMessage_t tx{};
        tx.header.msgType                         = VSO_MSG_CLIENT_HELLO;
        tx.header.seq                             = 1U;
        tx.body.clientHello.maxFrameSize          = VSO_MAX_ENCODED_FRAME_SIZE;
        tx.body.clientHello.requestedPeakPeriodMs = 125U;
        tx.body.clientHello.capabilities          = 0xCAFEBABEU;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.version, VSO_PROTOCOL_VERSION);
        EXPECT_EQ(rx.header.msgType, VSO_MSG_CLIENT_HELLO);
        EXPECT_EQ(rx.header.seq, 1U);
        EXPECT_EQ(rx.body.clientHello.maxFrameSize, VSO_MAX_ENCODED_FRAME_SIZE);
        EXPECT_EQ(rx.body.clientHello.requestedPeakPeriodMs, 125U);
        EXPECT_EQ(rx.body.clientHello.capabilities, 0xCAFEBABEU);
    }

    {
        vsoMessage_t tx{};
        tx.header.msgType                      = VSO_MSG_SERVER_HELLO;
        tx.header.seq                          = 2U;
        tx.body.serverHello.maxFrameSize       = VSO_MAX_ENCODED_FRAME_SIZE;
        tx.body.serverHello.activePeakPeriodMs = 50U;
        tx.body.serverHello.sessionEpoch       = 42U;
        tx.body.serverHello.capabilities       = 0x00000003U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.serverHello.maxFrameSize, VSO_MAX_ENCODED_FRAME_SIZE);
        EXPECT_EQ(rx.body.serverHello.activePeakPeriodMs, 50U);
        EXPECT_EQ(rx.body.serverHello.sessionEpoch, 42U);
        EXPECT_EQ(rx.body.serverHello.capabilities, 0x00000003U);
    }
}

void verifyPingAndEmptyControlRoundTrip()
{
    const std::array<uint8_t, 2U> pingTypes = {
        static_cast<uint8_t>(VSO_MSG_PING),
        static_cast<uint8_t>(VSO_MSG_PONG),
    };
    for (const uint8_t msgType : pingTypes)
    {
        vsoMessage_t tx{};
        tx.header.msgType            = msgType;
        tx.header.seq                = 3U;
        tx.body.pingPong.timestampMs = 0x12345678U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.body.pingPong.timestampMs, 0x12345678U);
    }

    {
        vsoMessage_t tx{};
        tx.header.msgType = VSO_MSG_REQUEST_SNAPSHOT;
        tx.header.seq     = 4U;
        const auto rx     = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, VSO_MSG_REQUEST_SNAPSHOT);
        EXPECT_EQ(rx.header.payloadLen, 0U);
    }

    {
        vsoMessage_t tx{};
        tx.header.msgType = VSO_MSG_SERVER_GOODBYE;
        tx.header.seq     = 9U;
        const auto rx     = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, VSO_MSG_SERVER_GOODBYE);
        EXPECT_EQ(rx.header.payloadLen, 0U);
    }
}

void verifySnapshotAndAckRoundTrip()
{
    {
        vsoMessage_t tx{};
        tx.header.msgType                  = VSO_MSG_SNAPSHOT_BEGIN;
        tx.header.seq                      = 5U;
        tx.body.snapshotBegin.snapshotId   = 7U;
        tx.body.snapshotBegin.deviceCount  = 3U;
        tx.body.snapshotBegin.sessionCount = 11U;
        const auto rx                      = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.snapshotBegin.snapshotId, 7U);
        EXPECT_EQ(rx.body.snapshotBegin.deviceCount, 3U);
        EXPECT_EQ(rx.body.snapshotBegin.sessionCount, 11U);
    }

    {
        vsoMessage_t tx{};
        tx.header.msgType              = VSO_MSG_SNAPSHOT_END;
        tx.header.seq                  = 6U;
        tx.body.snapshotEnd.snapshotId = 7U;
        const auto rx                  = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.snapshotEnd.snapshotId, 7U);
    }

    const std::array<uint8_t, 2U> ackTypes = {
        static_cast<uint8_t>(VSO_MSG_ACK),
        static_cast<uint8_t>(VSO_MSG_NACK),
    };
    for (const uint8_t msgType : ackTypes)
    {
        vsoMessage_t tx{};
        tx.header.msgType      = msgType;
        tx.header.seq          = 7U;
        tx.body.ack.refSeq     = 99U;
        tx.body.ack.refMsgType = VSO_MSG_SET_SESSION_VOLUME;
        tx.body.ack.status     = static_cast<uint8_t>(
            (msgType == VSO_MSG_ACK) ? VSO_STATUS_OK
                                     : VSO_STATUS_ERR_NOT_FOUND);

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.body.ack.refSeq, 99U);
        EXPECT_EQ(rx.body.ack.refMsgType, VSO_MSG_SET_SESSION_VOLUME);
        EXPECT_EQ(rx.body.ack.status, tx.body.ack.status);
    }
}

void verifyVolumeCommandsRoundTrip()
{
    const std::array<uint8_t, 2U> volTypes = {
        static_cast<uint8_t>(VSO_MSG_SET_DEVICE_VOLUME),
        static_cast<uint8_t>(VSO_MSG_SET_SESSION_VOLUME),
    };
    for (const uint8_t msgType : volTypes)
    {
        vsoMessage_t tx{};
        tx.header.msgType        = msgType;
        tx.header.flags          = VSO_FLAG_ACK_REQUESTED;
        tx.body.setVolume.handle = 7U;
        tx.body.setVolume.volume = 20000U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.header.flags, VSO_FLAG_ACK_REQUESTED);
        EXPECT_EQ(rx.body.setVolume.handle, 7U);
        EXPECT_EQ(rx.body.setVolume.volume, 20000U);
    }
}

void verifyMuteAndPeakCommandsRoundTrip()
{
    const std::array<uint8_t, 2U> muteTypes = {
        static_cast<uint8_t>(VSO_MSG_SET_DEVICE_MUTE),
        static_cast<uint8_t>(VSO_MSG_SET_SESSION_MUTE),
    };
    for (const uint8_t msgType : muteTypes)
    {
        vsoMessage_t tx{};
        tx.header.msgType        = msgType;
        tx.body.setMute.handle   = 9U;
        tx.body.setMute.bIsMuted = 1U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.body.setMute.handle, 9U);
        EXPECT_EQ(rx.body.setMute.bIsMuted, 1U);
    }

    vsoMessage_t tx{};
    tx.header.msgType              = VSO_MSG_SET_PEAK_PERIOD;
    tx.body.setPeakPeriod.periodMs = 60U;

    const auto rx = roundTripViaFrame(tx);
    EXPECT_EQ(rx.body.setPeakPeriod.periodMs, 60U);
}

} // namespace

/* ========================================================================== */
/* Tests                                                                      */
/* ========================================================================== */

TEST(CodecTest, Uq1_15ConversionsAndClamping)
{
    verifyUq115Clamping();
    verifyUq115FloatRoundTrip();
}

TEST(CodecTest, CopyNameUtf8SafeTruncation)
{
    char    dst[VSO_MAX_NAME_LEN + 1U]{};
    uint8_t len = 0U;

    // 63 ASCII bytes + 3-byte UTF-8 euro sign (0xE2 0x82 0xAC) -> truncate at 63
    std::string input(63U, 'A');
    input.push_back(static_cast<char>(0xE2U));
    input.push_back(static_cast<char>(0x82U));
    input.push_back(static_cast<char>(0xACU));

    vsoCopyName(dst, &len, input.data(), input.size());
    EXPECT_EQ(len, 63U);
    EXPECT_EQ(std::string(dst), std::string(63U, 'A'));
}

TEST(CodecTest, LinkControlMessagesRoundTrip)
{
    verifyHelloMessagesRoundTrip();
    verifyPingAndEmptyControlRoundTrip();
    verifySnapshotAndAckRoundTrip();
}

TEST(CodecTest, DeviceMessagesRoundTrip)
{
    {
        vsoMessage_t tx{};
        tx.header.msgType                = VSO_MSG_DEVICE_ADDED;
        tx.header.seq                    = 10U;
        tx.body.deviceAdded.deviceHandle = 1U;
        tx.body.deviceAdded.state        = VSO_DEVICE_STATE_ACTIVE;
        tx.body.deviceAdded.bIsDefault   = 1U;
        tx.body.deviceAdded.volume       = vsoUq115FromFloat(0.75F);
        tx.body.deviceAdded.bIsMuted     = 0U;
        const std::string name           = "MacBook Pro Speakers";
        vsoCopyName(tx.body.deviceAdded.name, &tx.body.deviceAdded.nameLen,
                    name.data(), name.size());

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceAdded.deviceHandle, 1U);
        EXPECT_EQ(rx.body.deviceAdded.state, VSO_DEVICE_STATE_ACTIVE);
        EXPECT_EQ(rx.body.deviceAdded.bIsDefault, 1U);
        EXPECT_EQ(rx.body.deviceAdded.volume, vsoUq115FromFloat(0.75F));
        EXPECT_EQ(rx.body.deviceAdded.bIsMuted, 0U);
        EXPECT_EQ(std::string(rx.body.deviceAdded.name), name);
    }

    {
        vsoMessage_t tx{};
        tx.header.msgType                  = VSO_MSG_DEVICE_REMOVED;
        tx.body.deviceRemoved.deviceHandle = 42U;
        const auto rx                      = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceRemoved.deviceHandle, 42U);
    }

    // Partial field mask update (only volume + mute)
    {
        vsoMessage_t tx{};
        tx.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
        tx.body.deviceUpdated.deviceHandle = 5U;
        tx.body.deviceUpdated.fieldMask =
            static_cast<uint8_t>(VSO_DEV_FIELD_VOLUME | VSO_DEV_FIELD_MUTE);
        tx.body.deviceUpdated.volume   = VSO_UQ1_15_ONE;
        tx.body.deviceUpdated.bIsMuted = 1U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceUpdated.deviceHandle, 5U);
        EXPECT_EQ(
            rx.body.deviceUpdated.fieldMask,
            static_cast<uint8_t>(VSO_DEV_FIELD_VOLUME | VSO_DEV_FIELD_MUTE));
        EXPECT_EQ(rx.body.deviceUpdated.volume, VSO_UQ1_15_ONE);
        EXPECT_EQ(rx.body.deviceUpdated.bIsMuted, 1U);
        // Compact payloadLen: 2 (handle) + 1 (mask) + 2 (vol) + 1 (mute) = 6
        EXPECT_EQ(rx.header.payloadLen, 6U);
    }

    // All device fields updated
    {
        vsoMessage_t tx{};
        tx.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
        tx.body.deviceUpdated.deviceHandle = 6U;
        tx.body.deviceUpdated.fieldMask    = VSO_DEV_FIELD_ALL_VALID;
        tx.body.deviceUpdated.state        = VSO_DEVICE_STATE_UNPLUGGED;
        tx.body.deviceUpdated.bIsDefault   = 0U;
        tx.body.deviceUpdated.volume       = 12345U;
        tx.body.deviceUpdated.bIsMuted     = 1U;
        const std::string name             = "USB DAC";
        vsoCopyName(tx.body.deviceUpdated.name, &tx.body.deviceUpdated.nameLen,
                    name.data(), name.size());

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceUpdated.state, VSO_DEVICE_STATE_UNPLUGGED);
        EXPECT_EQ(rx.body.deviceUpdated.bIsDefault, 0U);
        EXPECT_EQ(rx.body.deviceUpdated.volume, 12345U);
        EXPECT_EQ(rx.body.deviceUpdated.bIsMuted, 1U);
        EXPECT_EQ(std::string(rx.body.deviceUpdated.name), name);
    }
}

TEST(CodecTest, SessionMessagesRoundTrip)
{
    {
        vsoMessage_t tx{};
        tx.header.msgType                      = VSO_MSG_SESSION_ADDED;
        tx.body.sessionAdded.sessionHandle     = 100U;
        tx.body.sessionAdded.deviceHandle      = 1U;
        tx.body.sessionAdded.processId         = 98765U;
        tx.body.sessionAdded.state             = VSO_SESSION_STATE_ACTIVE;
        tx.body.sessionAdded.controlCapability = VSO_CONTROL_PENDING_AUTH;
        tx.body.sessionAdded.bIsSystemSounds   = 0U;
        tx.body.sessionAdded.volume            = vsoUq115FromFloat(0.42F);
        tx.body.sessionAdded.bIsMuted          = 1U;
        const std::string name                 = "Spotify";
        vsoCopyName(tx.body.sessionAdded.name, &tx.body.sessionAdded.nameLen,
                    name.data(), name.size());

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.sessionAdded.sessionHandle, 100U);
        EXPECT_EQ(rx.body.sessionAdded.deviceHandle, 1U);
        EXPECT_EQ(rx.body.sessionAdded.processId, 98765U);
        EXPECT_EQ(rx.body.sessionAdded.state, VSO_SESSION_STATE_ACTIVE);
        EXPECT_EQ(rx.body.sessionAdded.controlCapability,
                  VSO_CONTROL_PENDING_AUTH);
        EXPECT_EQ(rx.body.sessionAdded.bIsSystemSounds, 0U);
        EXPECT_EQ(rx.body.sessionAdded.volume, vsoUq115FromFloat(0.42F));
        EXPECT_EQ(rx.body.sessionAdded.bIsMuted, 1U);
        EXPECT_EQ(std::string(rx.body.sessionAdded.name), name);
    }

    {
        vsoMessage_t tx{};
        tx.header.msgType                    = VSO_MSG_SESSION_REMOVED;
        tx.body.sessionRemoved.sessionHandle = 100U;
        const auto rx                        = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.sessionRemoved.sessionHandle, 100U);
    }

    {
        vsoMessage_t tx{};
        tx.header.msgType                    = VSO_MSG_SESSION_UPDATED;
        tx.body.sessionUpdated.sessionHandle = 100U;
        tx.body.sessionUpdated.fieldMask     = static_cast<uint8_t>(
            VSO_SESS_FIELD_CONTROL_CAPABILITY | VSO_SESS_FIELD_STATE);
        tx.body.sessionUpdated.state             = VSO_SESSION_STATE_INACTIVE;
        tx.body.sessionUpdated.controlCapability = VSO_CONTROL_FULL;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.sessionUpdated.sessionHandle, 100U);
        EXPECT_EQ(rx.body.sessionUpdated.fieldMask,
                  static_cast<uint8_t>(VSO_SESS_FIELD_CONTROL_CAPABILITY |
                                       VSO_SESS_FIELD_STATE));
        EXPECT_EQ(rx.body.sessionUpdated.state, VSO_SESSION_STATE_INACTIVE);
        EXPECT_EQ(rx.body.sessionUpdated.controlCapability, VSO_CONTROL_FULL);
    }
}

TEST(CodecTest, PeakBatchMaxEntriesRoundTrip)
{
    vsoMessage_t tx{};
    tx.header.msgType       = VSO_MSG_PEAK_BATCH;
    tx.body.peakBatch.count = static_cast<uint8_t>(VSO_MAX_PEAK_BATCH_ENTRIES);

    for (size_t i = 0U; i < VSO_MAX_PEAK_BATCH_ENTRIES; ++i)
    {
        tx.body.peakBatch.entries[i].kind   = static_cast<uint8_t>(i % 2U);
        tx.body.peakBatch.entries[i].handle = static_cast<uint16_t>(i + 1U);
        tx.body.peakBatch.entries[i].peak =
            static_cast<vsoUq115_t>((i * 655U) % (VSO_UQ1_15_ONE + 1U));
    }

    const auto rx = roundTripViaFrame(tx);
    ASSERT_EQ(rx.body.peakBatch.count, VSO_MAX_PEAK_BATCH_ENTRIES);
    for (size_t i = 0U; i < VSO_MAX_PEAK_BATCH_ENTRIES; ++i)
    {
        EXPECT_EQ(rx.body.peakBatch.entries[i].kind,
                  tx.body.peakBatch.entries[i].kind);
        EXPECT_EQ(rx.body.peakBatch.entries[i].handle,
                  tx.body.peakBatch.entries[i].handle);
        EXPECT_EQ(rx.body.peakBatch.entries[i].peak,
                  tx.body.peakBatch.entries[i].peak);
    }
}

TEST(CodecTest, ClientCommandsRoundTrip)
{
    verifyVolumeCommandsRoundTrip();
    verifyMuteAndPeakCommandsRoundTrip();
}

TEST(CodecTest, RejectsInvalidPackets)
{
    std::array<uint8_t, VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE> buf{};
    size_t                                                      len = 0U;
    vsoMessage_t                                                out{};

    // Version mismatch
    vsoMessage_t badVer{};
    badVer.header.version = 99U;
    badVer.header.msgType = VSO_MSG_REQUEST_SNAPSHOT;
    ASSERT_EQ(vsoEncodePacket(&badVer, buf.data(), buf.size(), &len),
              VSO_STATUS_OK);
    EXPECT_EQ(vsoDecodePacket(buf.data(), len, &out),
              VSO_STATUS_ERR_VERSION_MISMATCH);

    // Unknown message type on encode & decode
    vsoMessage_t unknown{};
    unknown.header.msgType = 0xFEU;
    EXPECT_EQ(vsoEncodePacket(&unknown, buf.data(), buf.size(), &len),
              VSO_STATUS_ERR_UNKNOWN_MSG);

    const std::array<uint8_t, 6U> unknownRaw = {
        VSO_PROTOCOL_VERSION, 0xFEU, 0U, 0U, 0U, 0U,
    };
    EXPECT_EQ(vsoDecodePacket(unknownRaw.data(), unknownRaw.size(), &out),
              VSO_STATUS_ERR_UNKNOWN_MSG);

    // Out-of-range UQ1.15 (> 0x8000) rejected on encode and decode
    vsoMessage_t badVol{};
    badVol.header.msgType        = VSO_MSG_SET_DEVICE_VOLUME;
    badVol.body.setVolume.handle = 1U;
    badVol.body.setVolume.volume = static_cast<vsoUq115_t>(VSO_UQ1_15_ONE + 1U);
    EXPECT_EQ(vsoEncodePacket(&badVol, buf.data(), buf.size(), &len),
              VSO_STATUS_ERR_BAD_PAYLOAD);

    const std::array<uint8_t, 10U> badVolRaw = {
        VSO_PROTOCOL_VERSION,
        VSO_MSG_SET_DEVICE_VOLUME,
        0U,
        0U,
        4U,
        0U,
        1U,
        0U,
        0x01U,
        0x80U, // 0x8001 > 0x8000
    };
    EXPECT_EQ(vsoDecodePacket(badVolRaw.data(), badVolRaw.size(), &out),
              VSO_STATUS_ERR_BAD_PAYLOAD);

    // Empty fieldMask rejected for DEVICE_UPDATED
    vsoMessage_t emptyMask{};
    emptyMask.header.msgType                  = VSO_MSG_DEVICE_UPDATED;
    emptyMask.body.deviceUpdated.deviceHandle = 1U;
    emptyMask.body.deviceUpdated.fieldMask    = 0U;
    EXPECT_EQ(vsoEncodePacket(&emptyMask, buf.data(), buf.size(), &len),
              VSO_STATUS_ERR_BAD_PAYLOAD);

    // Trailing garbage byte rejected
    const std::array<uint8_t, 7U> trailingByte = {
        VSO_PROTOCOL_VERSION, VSO_MSG_REQUEST_SNAPSHOT, 0U, 0U, 1U, 0U, 0xFFU,
    };
    EXPECT_EQ(vsoDecodePacket(trailingByte.data(), trailingByte.size(), &out),
              VSO_STATUS_ERR_BAD_PAYLOAD);
}
