/**
 * @file CodecTest.cpp
 * @brief Unit tests for wire_protocol packet serialization, deserialization,
 *        UQ1.15 fixed-point conversion, and UTF-8 name truncation.
 */

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/wire_protocol/codec.h>
#include <vmxdeck/wire_protocol/frame.h>
#include <vmxdeck/wire_protocol/usb_identity.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

/* ==== Static Function Implementations ===================================== */

namespace
{

vmxDeckMessage_t
roundTripViaFrame
(
    const vmxDeckMessage_t &input
)
{
    std::array<uint8_t, VMXDECK_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t                                              frameLen = 0U;
    EXPECT_EQ(
        vmxDeckEncodeMessage(&input, frame.data(), frame.size(), &frameLen),
        VMXDECK_STATUS_OK
    );

    struct RxState
    {
        vmxDeckMessage_t msg{};
        vmxDeckStatus_t  status = VMXDECK_STATUS_ERR_BAD_PAYLOAD;
        size_t           count  = 0U;
    } rx;

    vmxDeckFrameDecoder_t dec{};
    vmxDeckFrameDecoderInit(&dec);

    vmxDeckFrameDecoderFeed(
        &dec, frame.data(), frameLen,
        [](const uint8_t *pPkt, size_t pktLen, void *pUd)
        {
            auto *pSt   = static_cast<RxState *>(pUd);
            pSt->status = vmxDeckDecodePacket(pPkt, pktLen, &pSt->msg);
            pSt->count++;
        },
        &rx
    );

    EXPECT_EQ(dec.framesOk, 1U);
    EXPECT_EQ(rx.count, 1U);
    EXPECT_EQ(rx.status, VMXDECK_STATUS_OK);
    return rx.msg;
}

void
verifyUq115Clamping()
{
    EXPECT_EQ(vmxDeckUq115FromFloat(0.0F), VMXDECK_UQ1_15_ZERO);
    EXPECT_EQ(vmxDeckUq115FromFloat(0.5F), static_cast<vmxDeckUq115_t>(16384U));
    EXPECT_EQ(vmxDeckUq115FromFloat(1.0F), VMXDECK_UQ1_15_ONE);

    // Out-of-range and NaN clamping
    EXPECT_EQ(vmxDeckUq115FromFloat(-0.25F), VMXDECK_UQ1_15_ZERO);
    EXPECT_EQ(vmxDeckUq115FromFloat(1.5F), VMXDECK_UQ1_15_ONE);
    EXPECT_EQ(
        vmxDeckUq115FromFloat(std::numeric_limits<float>::quiet_NaN()),
        VMXDECK_UQ1_15_ZERO
    );
    EXPECT_EQ(
        vmxDeckUq115FromFloat(-std::numeric_limits<float>::infinity()),
        VMXDECK_UQ1_15_ZERO
    );
    EXPECT_EQ(
        vmxDeckUq115FromFloat(std::numeric_limits<float>::infinity()),
        VMXDECK_UQ1_15_ONE
    );
}

void
verifyUq115FloatRoundTrip()
{
    // Exact round-trip at endpoints and 0.5
    EXPECT_FLOAT_EQ(vmxDeckUq115ToFloat(VMXDECK_UQ1_15_ZERO), 0.0F);
    EXPECT_FLOAT_EQ(vmxDeckUq115ToFloat(16384U), 0.5F);
    EXPECT_FLOAT_EQ(vmxDeckUq115ToFloat(VMXDECK_UQ1_15_ONE), 1.0F);
    EXPECT_FLOAT_EQ(vmxDeckUq115ToFloat(0xFFFFU), 1.0F);

    // Precision check: worst-case quantization error <= 0.5 LSB = 1/65536
    for (int i = 0; i <= 1000; ++i)
    {
        const float f  = static_cast<float>(i) / 1000.0F;
        const float rt = vmxDeckUq115ToFloat(vmxDeckUq115FromFloat(f));
        EXPECT_NEAR(rt, f, (1.0F / 65536.0F) + 1e-6F);
    }
}

void
verifyHelloMessagesRoundTrip()
{
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                = VMXDECK_MSG_CLIENT_HELLO;
        tx.header.seq                    = 1U;
        tx.body.clientHello.maxFrameSize = VMXDECK_MAX_ENCODED_FRAME_SIZE;
        tx.body.clientHello.requestedPeakPeriodMs = 125U;
        tx.body.clientHello.capabilities          = 0xCAFEBABEU;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.version, VMXDECK_PROTOCOL_VERSION);
        EXPECT_EQ(rx.header.msgType, VMXDECK_MSG_CLIENT_HELLO);
        EXPECT_EQ(rx.header.seq, 1U);
        EXPECT_EQ(
            rx.body.clientHello.maxFrameSize, VMXDECK_MAX_ENCODED_FRAME_SIZE
        );
        EXPECT_EQ(rx.body.clientHello.requestedPeakPeriodMs, 125U);
        EXPECT_EQ(rx.body.clientHello.capabilities, 0xCAFEBABEU);
    }

    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                      = VMXDECK_MSG_SERVER_HELLO;
        tx.header.seq                          = 2U;
        tx.body.serverHello.maxFrameSize       = VMXDECK_MAX_ENCODED_FRAME_SIZE;
        tx.body.serverHello.activePeakPeriodMs = 50U;
        tx.body.serverHello.sessionEpoch       = 42U;
        tx.body.serverHello.capabilities       = 0x00000003U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(
            rx.body.serverHello.maxFrameSize, VMXDECK_MAX_ENCODED_FRAME_SIZE
        );
        EXPECT_EQ(rx.body.serverHello.activePeakPeriodMs, 50U);
        EXPECT_EQ(rx.body.serverHello.sessionEpoch, 42U);
        EXPECT_EQ(rx.body.serverHello.capabilities, 0x00000003U);
    }
}

void
verifyPingAndEmptyControlRoundTrip()
{
    const std::array<uint8_t, 2U> pingTypes = {
        static_cast<uint8_t>(VMXDECK_MSG_PING),
        static_cast<uint8_t>(VMXDECK_MSG_PONG),
    };
    for (const uint8_t msgType : pingTypes)
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType            = msgType;
        tx.header.seq                = 3U;
        tx.body.pingPong.timestampMs = 0x12345678U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.body.pingPong.timestampMs, 0x12345678U);
    }

    {
        vmxDeckMessage_t tx{};
        tx.header.msgType = VMXDECK_MSG_REQUEST_SNAPSHOT;
        tx.header.seq     = 4U;
        const auto rx     = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, VMXDECK_MSG_REQUEST_SNAPSHOT);
        EXPECT_EQ(rx.header.payloadLen, 0U);
    }

    {
        vmxDeckMessage_t tx{};
        tx.header.msgType = VMXDECK_MSG_SERVER_GOODBYE;
        tx.header.seq     = 9U;
        const auto rx     = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, VMXDECK_MSG_SERVER_GOODBYE);
        EXPECT_EQ(rx.header.payloadLen, 0U);
    }
}

void
verifySnapshotAndAckRoundTrip()
{
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                  = VMXDECK_MSG_SNAPSHOT_BEGIN;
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
        vmxDeckMessage_t tx{};
        tx.header.msgType              = VMXDECK_MSG_SNAPSHOT_END;
        tx.header.seq                  = 6U;
        tx.body.snapshotEnd.snapshotId = 7U;
        const auto rx                  = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.snapshotEnd.snapshotId, 7U);
    }

    const std::array<uint8_t, 2U> ackTypes = {
        static_cast<uint8_t>(VMXDECK_MSG_ACK),
        static_cast<uint8_t>(VMXDECK_MSG_NACK),
    };
    for (const uint8_t msgType : ackTypes)
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType      = msgType;
        tx.header.seq          = 7U;
        tx.body.ack.refSeq     = 99U;
        tx.body.ack.refMsgType = VMXDECK_MSG_SET_SESSION_VOLUME;
        tx.body.ack.status     = static_cast<uint8_t>(
            (msgType == VMXDECK_MSG_ACK) ? VMXDECK_STATUS_OK
                                         : VMXDECK_STATUS_ERR_NOT_FOUND
        );

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.body.ack.refSeq, 99U);
        EXPECT_EQ(rx.body.ack.refMsgType, VMXDECK_MSG_SET_SESSION_VOLUME);
        EXPECT_EQ(rx.body.ack.status, tx.body.ack.status);
    }
}

void
verifyVolumeCommandsRoundTrip()
{
    const std::array<uint8_t, 2U> volTypes = {
        static_cast<uint8_t>(VMXDECK_MSG_SET_DEVICE_VOLUME),
        static_cast<uint8_t>(VMXDECK_MSG_SET_SESSION_VOLUME),
    };
    for (const uint8_t msgType : volTypes)
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType        = msgType;
        tx.header.flags          = VMXDECK_FLAG_ACK_REQUESTED;
        tx.body.setVolume.handle = 7U;
        tx.body.setVolume.volume = 20000U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.header.flags, VMXDECK_FLAG_ACK_REQUESTED);
        EXPECT_EQ(rx.body.setVolume.handle, 7U);
        EXPECT_EQ(rx.body.setVolume.volume, 20000U);
    }
}

void
verifyMuteAndPeakCommandsRoundTrip()
{
    const std::array<uint8_t, 2U> muteTypes = {
        static_cast<uint8_t>(VMXDECK_MSG_SET_DEVICE_MUTE),
        static_cast<uint8_t>(VMXDECK_MSG_SET_SESSION_MUTE),
    };
    for (const uint8_t msgType : muteTypes)
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType        = msgType;
        tx.body.setMute.handle   = 9U;
        tx.body.setMute.bIsMuted = 1U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msgType, msgType);
        EXPECT_EQ(rx.body.setMute.handle, 9U);
        EXPECT_EQ(rx.body.setMute.bIsMuted, 1U);
    }

    vmxDeckMessage_t tx{};
    tx.header.msgType              = VMXDECK_MSG_SET_PEAK_PERIOD;
    tx.body.setPeakPeriod.periodMs = 60U;

    const auto rx = roundTripViaFrame(tx);
    EXPECT_EQ(rx.body.setPeakPeriod.periodMs, 60U);
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    CodecTest,
    Uq1_15ConversionsAndClamping
)
{
    verifyUq115Clamping();
    verifyUq115FloatRoundTrip();
}

TEST(
    CodecTest,
    CopyNameUtf8SafeTruncation
)
{
    char    dst[VMXDECK_MAX_NAME_LEN + 1U]{};
    uint8_t len = 0U;

    // 63 ASCII bytes + 3-byte UTF-8 euro sign (0xE2 0x82 0xAC) -> truncate at 63
    std::string input(63U, 'A');
    input.push_back(static_cast<char>(0xE2U));
    input.push_back(static_cast<char>(0x82U));
    input.push_back(static_cast<char>(0xACU));

    vmxDeckCopyName(dst, &len, input.data(), input.size());
    EXPECT_EQ(len, 63U);
    EXPECT_EQ(std::string(dst), std::string(63U, 'A'));
}

TEST(
    CodecTest,
    LinkControlMessagesRoundTrip
)
{
    verifyHelloMessagesRoundTrip();
    verifyPingAndEmptyControlRoundTrip();
    verifySnapshotAndAckRoundTrip();
}

TEST(
    CodecTest,
    DeviceMessagesRoundTrip
)
{
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                = VMXDECK_MSG_DEVICE_ADDED;
        tx.header.seq                    = 10U;
        tx.body.deviceAdded.deviceHandle = 1U;
        tx.body.deviceAdded.state        = VMXDECK_DEVICE_STATE_ACTIVE;
        tx.body.deviceAdded.bIsDefault   = 1U;
        tx.body.deviceAdded.volume       = vmxDeckUq115FromFloat(0.75F);
        tx.body.deviceAdded.bIsMuted     = 0U;
        const std::string name           = "MacBook Pro Speakers";
        vmxDeckCopyName(
            tx.body.deviceAdded.name, &tx.body.deviceAdded.nameLen, name.data(),
            name.size()
        );

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceAdded.deviceHandle, 1U);
        EXPECT_EQ(rx.body.deviceAdded.state, VMXDECK_DEVICE_STATE_ACTIVE);
        EXPECT_EQ(rx.body.deviceAdded.bIsDefault, 1U);
        EXPECT_EQ(rx.body.deviceAdded.volume, vmxDeckUq115FromFloat(0.75F));
        EXPECT_EQ(rx.body.deviceAdded.bIsMuted, 0U);
        EXPECT_EQ(std::string(rx.body.deviceAdded.name), name);
    }

    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                  = VMXDECK_MSG_DEVICE_REMOVED;
        tx.body.deviceRemoved.deviceHandle = 42U;
        const auto rx                      = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceRemoved.deviceHandle, 42U);
    }

    // Partial field mask update (only volume + mute)
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
        tx.body.deviceUpdated.deviceHandle = 5U;
        tx.body.deviceUpdated.fieldMask    = static_cast<uint8_t>(
            VMXDECK_DEV_FIELD_VOLUME | VMXDECK_DEV_FIELD_MUTE
        );
        tx.body.deviceUpdated.volume   = VMXDECK_UQ1_15_ONE;
        tx.body.deviceUpdated.bIsMuted = 1U;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceUpdated.deviceHandle, 5U);
        EXPECT_EQ(
            rx.body.deviceUpdated.fieldMask,
            static_cast<uint8_t>(
                VMXDECK_DEV_FIELD_VOLUME | VMXDECK_DEV_FIELD_MUTE
            )
        );
        EXPECT_EQ(rx.body.deviceUpdated.volume, VMXDECK_UQ1_15_ONE);
        EXPECT_EQ(rx.body.deviceUpdated.bIsMuted, 1U);
        // Compact payloadLen: 2 (handle) + 1 (mask) + 2 (vol) + 1 (mute) = 6
        EXPECT_EQ(rx.header.payloadLen, 6U);
    }

    // All device fields updated
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
        tx.body.deviceUpdated.deviceHandle = 6U;
        tx.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_ALL_VALID;
        tx.body.deviceUpdated.state        = VMXDECK_DEVICE_STATE_UNPLUGGED;
        tx.body.deviceUpdated.bIsDefault   = 0U;
        tx.body.deviceUpdated.volume       = 12345U;
        tx.body.deviceUpdated.bIsMuted     = 1U;
        const std::string name             = "USB DAC";
        vmxDeckCopyName(
            tx.body.deviceUpdated.name, &tx.body.deviceUpdated.nameLen,
            name.data(), name.size()
        );

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.deviceUpdated.state, VMXDECK_DEVICE_STATE_UNPLUGGED);
        EXPECT_EQ(rx.body.deviceUpdated.bIsDefault, 0U);
        EXPECT_EQ(rx.body.deviceUpdated.volume, 12345U);
        EXPECT_EQ(rx.body.deviceUpdated.bIsMuted, 1U);
        EXPECT_EQ(std::string(rx.body.deviceUpdated.name), name);
    }
}

TEST(
    CodecTest,
    SessionMessagesRoundTrip
)
{
    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                      = VMXDECK_MSG_SESSION_ADDED;
        tx.body.sessionAdded.sessionHandle     = 100U;
        tx.body.sessionAdded.deviceHandle      = 1U;
        tx.body.sessionAdded.processId         = 98765U;
        tx.body.sessionAdded.state             = VMXDECK_SESSION_STATE_ACTIVE;
        tx.body.sessionAdded.controlCapability = VMXDECK_CONTROL_PENDING_AUTH;
        tx.body.sessionAdded.bIsSystemSounds   = 0U;
        tx.body.sessionAdded.volume            = vmxDeckUq115FromFloat(0.42F);
        tx.body.sessionAdded.bIsMuted          = 1U;
        const std::string name                 = "Spotify";
        vmxDeckCopyName(
            tx.body.sessionAdded.name, &tx.body.sessionAdded.nameLen,
            name.data(), name.size()
        );

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.sessionAdded.sessionHandle, 100U);
        EXPECT_EQ(rx.body.sessionAdded.deviceHandle, 1U);
        EXPECT_EQ(rx.body.sessionAdded.processId, 98765U);
        EXPECT_EQ(rx.body.sessionAdded.state, VMXDECK_SESSION_STATE_ACTIVE);
        EXPECT_EQ(
            rx.body.sessionAdded.controlCapability, VMXDECK_CONTROL_PENDING_AUTH
        );
        EXPECT_EQ(rx.body.sessionAdded.bIsSystemSounds, 0U);
        EXPECT_EQ(rx.body.sessionAdded.volume, vmxDeckUq115FromFloat(0.42F));
        EXPECT_EQ(rx.body.sessionAdded.bIsMuted, 1U);
        EXPECT_EQ(std::string(rx.body.sessionAdded.name), name);
    }

    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                    = VMXDECK_MSG_SESSION_REMOVED;
        tx.body.sessionRemoved.sessionHandle = 100U;
        const auto rx                        = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.sessionRemoved.sessionHandle, 100U);
    }

    {
        vmxDeckMessage_t tx{};
        tx.header.msgType                    = VMXDECK_MSG_SESSION_UPDATED;
        tx.body.sessionUpdated.sessionHandle = 100U;
        tx.body.sessionUpdated.fieldMask     = static_cast<uint8_t>(
            VMXDECK_SESS_FIELD_CONTROL_CAPABILITY | VMXDECK_SESS_FIELD_STATE
        );
        tx.body.sessionUpdated.state = VMXDECK_SESSION_STATE_INACTIVE;
        tx.body.sessionUpdated.controlCapability = VMXDECK_CONTROL_FULL;

        const auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.sessionUpdated.sessionHandle, 100U);
        EXPECT_EQ(
            rx.body.sessionUpdated.fieldMask,
            static_cast<uint8_t>(
                VMXDECK_SESS_FIELD_CONTROL_CAPABILITY | VMXDECK_SESS_FIELD_STATE
            )
        );
        EXPECT_EQ(rx.body.sessionUpdated.state, VMXDECK_SESSION_STATE_INACTIVE);
        EXPECT_EQ(
            rx.body.sessionUpdated.controlCapability, VMXDECK_CONTROL_FULL
        );
    }
}

TEST(
    CodecTest,
    PeakBatchMaxEntriesRoundTrip
)
{
    vmxDeckMessage_t tx{};
    tx.header.msgType = VMXDECK_MSG_PEAK_BATCH;
    tx.body.peakBatch.count =
        static_cast<uint8_t>(VMXDECK_MAX_PEAK_BATCH_ENTRIES);

    for (size_t i = 0U; i < VMXDECK_MAX_PEAK_BATCH_ENTRIES; ++i)
    {
        tx.body.peakBatch.entries[i].kind   = static_cast<uint8_t>(i % 2U);
        tx.body.peakBatch.entries[i].handle = static_cast<uint16_t>(i + 1U);
        tx.body.peakBatch.entries[i].peak =
            static_cast<vmxDeckUq115_t>((i * 655U) % (VMXDECK_UQ1_15_ONE + 1U));
    }

    const auto rx = roundTripViaFrame(tx);
    ASSERT_EQ(rx.body.peakBatch.count, VMXDECK_MAX_PEAK_BATCH_ENTRIES);
    for (size_t i = 0U; i < VMXDECK_MAX_PEAK_BATCH_ENTRIES; ++i)
    {
        EXPECT_EQ(
            rx.body.peakBatch.entries[i].kind, tx.body.peakBatch.entries[i].kind
        );
        EXPECT_EQ(
            rx.body.peakBatch.entries[i].handle,
            tx.body.peakBatch.entries[i].handle
        );
        EXPECT_EQ(
            rx.body.peakBatch.entries[i].peak, tx.body.peakBatch.entries[i].peak
        );
    }
}

TEST(
    CodecTest,
    ClientCommandsRoundTrip
)
{
    verifyVolumeCommandsRoundTrip();
    verifyMuteAndPeakCommandsRoundTrip();
}

TEST(
    CodecTest,
    RejectsInvalidPackets
)
{
    std::array<uint8_t, VMXDECK_HEADER_SIZE + VMXDECK_MAX_PAYLOAD_SIZE> buf{};
    size_t           len = 0U;
    vmxDeckMessage_t out{};

    // Version mismatch
    vmxDeckMessage_t badVer{};
    badVer.header.version = 99U;
    badVer.header.msgType = VMXDECK_MSG_REQUEST_SNAPSHOT;
    ASSERT_EQ(
        vmxDeckEncodePacket(&badVer, buf.data(), buf.size(), &len),
        VMXDECK_STATUS_OK
    );
    EXPECT_EQ(
        vmxDeckDecodePacket(buf.data(), len, &out),
        VMXDECK_STATUS_ERR_VERSION_MISMATCH
    );

    // Unknown message type on encode & decode
    vmxDeckMessage_t unknown{};
    unknown.header.msgType = 0xFEU;
    EXPECT_EQ(
        vmxDeckEncodePacket(&unknown, buf.data(), buf.size(), &len),
        VMXDECK_STATUS_ERR_UNKNOWN_MSG
    );

    const std::array<uint8_t, 6U> unknownRaw = {
        VMXDECK_PROTOCOL_VERSION, 0xFEU, 0U, 0U, 0U, 0U,
    };
    EXPECT_EQ(
        vmxDeckDecodePacket(unknownRaw.data(), unknownRaw.size(), &out),
        VMXDECK_STATUS_ERR_UNKNOWN_MSG
    );

    // Out-of-range UQ1.15 (> 0x8000) rejected on encode and decode
    vmxDeckMessage_t badVol{};
    badVol.header.msgType        = VMXDECK_MSG_SET_DEVICE_VOLUME;
    badVol.body.setVolume.handle = 1U;
    badVol.body.setVolume.volume =
        static_cast<vmxDeckUq115_t>(VMXDECK_UQ1_15_ONE + 1U);
    EXPECT_EQ(
        vmxDeckEncodePacket(&badVol, buf.data(), buf.size(), &len),
        VMXDECK_STATUS_ERR_BAD_PAYLOAD
    );

    const std::array<uint8_t, 10U> badVolRaw = {
        VMXDECK_PROTOCOL_VERSION,
        VMXDECK_MSG_SET_DEVICE_VOLUME,
        0U,
        0U,
        4U,
        0U,
        1U,
        0U,
        0x01U,
        0x80U, // 0x8001 > 0x8000
    };
    EXPECT_EQ(
        vmxDeckDecodePacket(badVolRaw.data(), badVolRaw.size(), &out),
        VMXDECK_STATUS_ERR_BAD_PAYLOAD
    );

    // Empty fieldMask rejected for DEVICE_UPDATED
    vmxDeckMessage_t emptyMask{};
    emptyMask.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
    emptyMask.body.deviceUpdated.deviceHandle = 1U;
    emptyMask.body.deviceUpdated.fieldMask    = 0U;
    EXPECT_EQ(
        vmxDeckEncodePacket(&emptyMask, buf.data(), buf.size(), &len),
        VMXDECK_STATUS_ERR_BAD_PAYLOAD
    );

    // Trailing garbage byte rejected
    const std::array<uint8_t, 7U> trailingByte = {
        VMXDECK_PROTOCOL_VERSION,
        VMXDECK_MSG_REQUEST_SNAPSHOT,
        0U,
        0U,
        1U,
        0U,
        0xFFU,
    };
    EXPECT_EQ(
        vmxDeckDecodePacket(trailingByte.data(), trailingByte.size(), &out),
        VMXDECK_STATUS_ERR_BAD_PAYLOAD
    );
}

TEST(
    CodecTest,
    UsbIdentityStringsAreNonEmpty
)
{
    static_assert(sizeof(VMXDECK_USB_MANUFACTURER_STR) > 1U);
    static_assert(sizeof(VMXDECK_USB_PRODUCT_STR) > 1U);
    static_assert(sizeof(VMXDECK_USB_SERIAL_PREFIX_STR) > 1U);
    EXPECT_STREQ(VMXDECK_USB_SERIAL_PREFIX_STR, "VXD-");
}
