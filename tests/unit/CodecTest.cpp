#include <gtest/gtest.h>

#include <vso/wire_protocol/codec.h>
#include <vso/wire_protocol/frame.h>

#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace
{

vso_message_t roundTripViaFrame(const vso_message_t &input)
{
    std::array<uint8_t, VSO_MAX_ENCODED_FRAME_SIZE> frame{};
    size_t frameLen = 0;
    EXPECT_EQ(vso_encode_message(&input, frame.data(), frame.size(), &frameLen), VSO_STATUS_OK);

    struct RxState
    {
        vso_message_t msg{};
        vso_status_t  status = VSO_STATUS_ERR_BAD_PAYLOAD;
        size_t        count  = 0;
    } rx;

    vso_frame_decoder_t dec{};
    vso_frame_decoder_init(&dec);

    vso_frame_decoder_feed(
        &dec,
        frame.data(),
        frameLen,
        [](const uint8_t *pkt, size_t pktLen, void *ud)
        {
            auto *st = static_cast<RxState *>(ud);
            st->status = vso_decode_packet(pkt, pktLen, &st->msg);
            st->count++;
        },
        &rx);

    EXPECT_EQ(dec.frames_ok, 1u);
    EXPECT_EQ(rx.count, 1u);
    EXPECT_EQ(rx.status, VSO_STATUS_OK);
    return rx.msg;
}

} // namespace

/* ==== UQ1.15 Fixed-Point Tests =========================================== */

TEST(CodecTest, Uq1_15ConversionsAndClamping)
{
    EXPECT_EQ(vso_uq1_15_from_float(0.0f), VSO_UQ1_15_ZERO);
    EXPECT_EQ(vso_uq1_15_from_float(0.5f), static_cast<vso_uq1_15_t>(16384u));
    EXPECT_EQ(vso_uq1_15_from_float(1.0f), VSO_UQ1_15_ONE);

    // Out-of-range and NaN clamping
    EXPECT_EQ(vso_uq1_15_from_float(-0.25f), VSO_UQ1_15_ZERO);
    EXPECT_EQ(vso_uq1_15_from_float(1.5f), VSO_UQ1_15_ONE);
    EXPECT_EQ(vso_uq1_15_from_float(std::numeric_limits<float>::quiet_NaN()), VSO_UQ1_15_ZERO);
    EXPECT_EQ(vso_uq1_15_from_float(-std::numeric_limits<float>::infinity()), VSO_UQ1_15_ZERO);
    EXPECT_EQ(vso_uq1_15_from_float(std::numeric_limits<float>::infinity()), VSO_UQ1_15_ONE);

    // Exact round-trip at endpoints and 0.5
    EXPECT_FLOAT_EQ(vso_uq1_15_to_float(VSO_UQ1_15_ZERO), 0.0f);
    EXPECT_FLOAT_EQ(vso_uq1_15_to_float(16384u), 0.5f);
    EXPECT_FLOAT_EQ(vso_uq1_15_to_float(VSO_UQ1_15_ONE), 1.0f);
    EXPECT_FLOAT_EQ(vso_uq1_15_to_float(0xFFFFu), 1.0f);

    // Precision check: worst-case quantization error <= 0.5 LSB = 1/65536
    for (int i = 0; i <= 1000; ++i)
    {
        float f = static_cast<float>(i) / 1000.0f;
        float rt = vso_uq1_15_to_float(vso_uq1_15_from_float(f));
        EXPECT_NEAR(rt, f, 1.0f / 65536.0f + 1e-6f);
    }
}

TEST(CodecTest, CopyNameUtf8SafeTruncation)
{
    char dst[VSO_MAX_NAME_LEN + 1u]{};
    uint8_t len = 0;

    // 63 ASCII bytes + 3-byte UTF-8 euro sign (0xE2 0x82 0xAC) -> must truncate cleanly at 63
    std::string input(63u, 'A');
    input.push_back(static_cast<char>(0xE2));
    input.push_back(static_cast<char>(0x82));
    input.push_back(static_cast<char>(0xAC));

    vso_copy_name(dst, &len, input.data(), input.size());
    EXPECT_EQ(len, 63u);
    EXPECT_EQ(std::string(dst), std::string(63u, 'A'));
}

/* ==== Message Round-Trip Tests =========================================== */

TEST(CodecTest, LinkControlMessagesRoundTrip)
{
    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_CLIENT_HELLO;
        tx.header.seq      = 1u;
        tx.body.client_hello.max_frame_size           = VSO_MAX_ENCODED_FRAME_SIZE;
        tx.body.client_hello.requested_peak_period_ms = 125u;
        tx.body.client_hello.capabilities             = 0xCAFEBABEu;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.version, VSO_PROTOCOL_VERSION);
        EXPECT_EQ(rx.header.msg_type, VSO_MSG_CLIENT_HELLO);
        EXPECT_EQ(rx.header.seq, 1u);
        EXPECT_EQ(rx.body.client_hello.max_frame_size, VSO_MAX_ENCODED_FRAME_SIZE);
        EXPECT_EQ(rx.body.client_hello.requested_peak_period_ms, 125u);
        EXPECT_EQ(rx.body.client_hello.capabilities, 0xCAFEBABEu);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_SERVER_HELLO;
        tx.header.seq      = 2u;
        tx.body.server_hello.max_frame_size        = VSO_MAX_ENCODED_FRAME_SIZE;
        tx.body.server_hello.active_peak_period_ms = 50u;
        tx.body.server_hello.session_epoch         = 42u;
        tx.body.server_hello.capabilities          = 0x00000003u;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.server_hello.max_frame_size, VSO_MAX_ENCODED_FRAME_SIZE);
        EXPECT_EQ(rx.body.server_hello.active_peak_period_ms, 50u);
        EXPECT_EQ(rx.body.server_hello.session_epoch, 42u);
        EXPECT_EQ(rx.body.server_hello.capabilities, 0x00000003u);
    }

    for (uint8_t msgType : {static_cast<uint8_t>(VSO_MSG_PING), static_cast<uint8_t>(VSO_MSG_PONG)})
    {
        vso_message_t tx{};
        tx.header.msg_type           = msgType;
        tx.header.seq                = 3u;
        tx.body.ping_pong.timestamp_ms = 0x12345678u;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msg_type, msgType);
        EXPECT_EQ(rx.body.ping_pong.timestamp_ms, 0x12345678u);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_REQUEST_SNAPSHOT;
        tx.header.seq      = 4u;
        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msg_type, VSO_MSG_REQUEST_SNAPSHOT);
        EXPECT_EQ(rx.header.payload_len, 0u);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_SERVER_GOODBYE;
        tx.header.seq      = 9u;
        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msg_type, VSO_MSG_SERVER_GOODBYE);
        EXPECT_EQ(rx.header.payload_len, 0u);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_SNAPSHOT_BEGIN;
        tx.header.seq      = 5u;
        tx.body.snapshot_begin.snapshot_id   = 7u;
        tx.body.snapshot_begin.device_count  = 3u;
        tx.body.snapshot_begin.session_count = 11u;
        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.snapshot_begin.snapshot_id, 7u);
        EXPECT_EQ(rx.body.snapshot_begin.device_count, 3u);
        EXPECT_EQ(rx.body.snapshot_begin.session_count, 11u);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_SNAPSHOT_END;
        tx.header.seq      = 6u;
        tx.body.snapshot_end.snapshot_id = 7u;
        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.snapshot_end.snapshot_id, 7u);
    }

    for (uint8_t msgType : {static_cast<uint8_t>(VSO_MSG_ACK), static_cast<uint8_t>(VSO_MSG_NACK)})
    {
        vso_message_t tx{};
        tx.header.msg_type     = msgType;
        tx.header.seq          = 7u;
        tx.body.ack.ref_seq      = 99u;
        tx.body.ack.ref_msg_type = VSO_MSG_SET_SESSION_VOLUME;
        tx.body.ack.status       = static_cast<uint8_t>((msgType == VSO_MSG_ACK) ? VSO_STATUS_OK : VSO_STATUS_ERR_NOT_FOUND);

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msg_type, msgType);
        EXPECT_EQ(rx.body.ack.ref_seq, 99u);
        EXPECT_EQ(rx.body.ack.ref_msg_type, VSO_MSG_SET_SESSION_VOLUME);
        EXPECT_EQ(rx.body.ack.status, tx.body.ack.status);
    }
}

TEST(CodecTest, DeviceMessagesRoundTrip)
{
    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_DEVICE_ADDED;
        tx.header.seq      = 10u;
        tx.body.device_added.device_handle = 1u;
        tx.body.device_added.state         = VSO_DEVICE_STATE_ACTIVE;
        tx.body.device_added.is_default    = 1u;
        tx.body.device_added.volume        = vso_uq1_15_from_float(0.75f);
        tx.body.device_added.is_muted      = 0u;
        const std::string name = "MacBook Pro Speakers";
        vso_copy_name(tx.body.device_added.name, &tx.body.device_added.name_len, name.data(), name.size());

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.device_added.device_handle, 1u);
        EXPECT_EQ(rx.body.device_added.state, VSO_DEVICE_STATE_ACTIVE);
        EXPECT_EQ(rx.body.device_added.is_default, 1u);
        EXPECT_EQ(rx.body.device_added.volume, vso_uq1_15_from_float(0.75f));
        EXPECT_EQ(rx.body.device_added.is_muted, 0u);
        EXPECT_EQ(std::string(rx.body.device_added.name), name);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_DEVICE_REMOVED;
        tx.body.device_removed.device_handle = 42u;
        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.device_removed.device_handle, 42u);
    }

    // Partial field mask update (only volume + mute)
    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_DEVICE_UPDATED;
        tx.body.device_updated.device_handle = 5u;
        tx.body.device_updated.field_mask    = static_cast<uint8_t>(VSO_DEV_FIELD_VOLUME | VSO_DEV_FIELD_MUTE);
        tx.body.device_updated.volume        = VSO_UQ1_15_ONE;
        tx.body.device_updated.is_muted      = 1u;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.device_updated.device_handle, 5u);
        EXPECT_EQ(rx.body.device_updated.field_mask, static_cast<uint8_t>(VSO_DEV_FIELD_VOLUME | VSO_DEV_FIELD_MUTE));
        EXPECT_EQ(rx.body.device_updated.volume, VSO_UQ1_15_ONE);
        EXPECT_EQ(rx.body.device_updated.is_muted, 1u);
        // Header payload_len should be compact: 2 (handle) + 1 (mask) + 2 (vol) + 1 (mute) = 6 bytes
        EXPECT_EQ(rx.header.payload_len, 6u);
    }

    // All device fields updated
    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_DEVICE_UPDATED;
        tx.body.device_updated.device_handle = 6u;
        tx.body.device_updated.field_mask    = VSO_DEV_FIELD_ALL_VALID;
        tx.body.device_updated.state         = VSO_DEVICE_STATE_UNPLUGGED;
        tx.body.device_updated.is_default    = 0u;
        tx.body.device_updated.volume        = 12345u;
        tx.body.device_updated.is_muted      = 1u;
        const std::string name = "USB DAC";
        vso_copy_name(tx.body.device_updated.name, &tx.body.device_updated.name_len, name.data(), name.size());

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.device_updated.state, VSO_DEVICE_STATE_UNPLUGGED);
        EXPECT_EQ(rx.body.device_updated.is_default, 0u);
        EXPECT_EQ(rx.body.device_updated.volume, 12345u);
        EXPECT_EQ(rx.body.device_updated.is_muted, 1u);
        EXPECT_EQ(std::string(rx.body.device_updated.name), name);
    }
}

TEST(CodecTest, SessionMessagesRoundTrip)
{
    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_SESSION_ADDED;
        tx.body.session_added.session_handle     = 100u;
        tx.body.session_added.device_handle      = 1u;
        tx.body.session_added.process_id         = 98765u;
        tx.body.session_added.state              = VSO_SESSION_STATE_ACTIVE;
        tx.body.session_added.control_capability = VSO_CONTROL_PENDING_AUTH;
        tx.body.session_added.is_system_sounds   = 0u;
        tx.body.session_added.volume             = vso_uq1_15_from_float(0.42f);
        tx.body.session_added.is_muted           = 1u;
        const std::string name = "Spotify";
        vso_copy_name(tx.body.session_added.name, &tx.body.session_added.name_len, name.data(), name.size());

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.session_added.session_handle, 100u);
        EXPECT_EQ(rx.body.session_added.device_handle, 1u);
        EXPECT_EQ(rx.body.session_added.process_id, 98765u);
        EXPECT_EQ(rx.body.session_added.state, VSO_SESSION_STATE_ACTIVE);
        EXPECT_EQ(rx.body.session_added.control_capability, VSO_CONTROL_PENDING_AUTH);
        EXPECT_EQ(rx.body.session_added.is_system_sounds, 0u);
        EXPECT_EQ(rx.body.session_added.volume, vso_uq1_15_from_float(0.42f));
        EXPECT_EQ(rx.body.session_added.is_muted, 1u);
        EXPECT_EQ(std::string(rx.body.session_added.name), name);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_SESSION_REMOVED;
        tx.body.session_removed.session_handle = 100u;
        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.session_removed.session_handle, 100u);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type = VSO_MSG_SESSION_UPDATED;
        tx.body.session_updated.session_handle     = 100u;
        tx.body.session_updated.field_mask         = static_cast<uint8_t>(VSO_SESS_FIELD_CONTROL_CAPABILITY | VSO_SESS_FIELD_STATE);
        tx.body.session_updated.state              = VSO_SESSION_STATE_INACTIVE;
        tx.body.session_updated.control_capability = VSO_CONTROL_FULL;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.session_updated.session_handle, 100u);
        EXPECT_EQ(rx.body.session_updated.field_mask, static_cast<uint8_t>(VSO_SESS_FIELD_CONTROL_CAPABILITY | VSO_SESS_FIELD_STATE));
        EXPECT_EQ(rx.body.session_updated.state, VSO_SESSION_STATE_INACTIVE);
        EXPECT_EQ(rx.body.session_updated.control_capability, VSO_CONTROL_FULL);
    }
}

TEST(CodecTest, PeakBatchMaxEntriesRoundTrip)
{
    vso_message_t tx{};
    tx.header.msg_type = VSO_MSG_PEAK_BATCH;
    tx.body.peak_batch.count = static_cast<uint8_t>(VSO_MAX_PEAK_BATCH_ENTRIES);

    for (size_t i = 0; i < VSO_MAX_PEAK_BATCH_ENTRIES; ++i)
    {
        tx.body.peak_batch.entries[i].kind   = static_cast<uint8_t>(i % 2u);
        tx.body.peak_batch.entries[i].handle = static_cast<uint16_t>(i + 1u);
        tx.body.peak_batch.entries[i].peak   = static_cast<vso_uq1_15_t>((i * 655u) % (VSO_UQ1_15_ONE + 1u));
    }

    auto rx = roundTripViaFrame(tx);
    ASSERT_EQ(rx.body.peak_batch.count, VSO_MAX_PEAK_BATCH_ENTRIES);
    for (size_t i = 0; i < VSO_MAX_PEAK_BATCH_ENTRIES; ++i)
    {
        EXPECT_EQ(rx.body.peak_batch.entries[i].kind, tx.body.peak_batch.entries[i].kind);
        EXPECT_EQ(rx.body.peak_batch.entries[i].handle, tx.body.peak_batch.entries[i].handle);
        EXPECT_EQ(rx.body.peak_batch.entries[i].peak, tx.body.peak_batch.entries[i].peak);
    }
}

TEST(CodecTest, ClientCommandsRoundTrip)
{
    for (uint8_t msgType : {static_cast<uint8_t>(VSO_MSG_SET_DEVICE_VOLUME),
                            static_cast<uint8_t>(VSO_MSG_SET_SESSION_VOLUME)})
    {
        vso_message_t tx{};
        tx.header.msg_type       = msgType;
        tx.header.flags          = VSO_FLAG_ACK_REQUESTED;
        tx.body.set_volume.handle = 7u;
        tx.body.set_volume.volume = 20000u;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msg_type, msgType);
        EXPECT_EQ(rx.header.flags, VSO_FLAG_ACK_REQUESTED);
        EXPECT_EQ(rx.body.set_volume.handle, 7u);
        EXPECT_EQ(rx.body.set_volume.volume, 20000u);
    }

    for (uint8_t msgType : {static_cast<uint8_t>(VSO_MSG_SET_DEVICE_MUTE),
                            static_cast<uint8_t>(VSO_MSG_SET_SESSION_MUTE)})
    {
        vso_message_t tx{};
        tx.header.msg_type       = msgType;
        tx.body.set_mute.handle   = 9u;
        tx.body.set_mute.is_muted = 1u;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.header.msg_type, msgType);
        EXPECT_EQ(rx.body.set_mute.handle, 9u);
        EXPECT_EQ(rx.body.set_mute.is_muted, 1u);
    }

    {
        vso_message_t tx{};
        tx.header.msg_type               = VSO_MSG_SET_PEAK_PERIOD;
        tx.body.set_peak_period.period_ms = 60u;

        auto rx = roundTripViaFrame(tx);
        EXPECT_EQ(rx.body.set_peak_period.period_ms, 60u);
    }
}

/* ==== Validation / Rejection Tests ======================================= */

TEST(CodecTest, RejectsInvalidPackets)
{
    std::array<uint8_t, VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE> buf{};
    size_t len = 0;
    vso_message_t out{};

    // Version mismatch
    vso_message_t badVer{};
    badVer.header.version  = 99u;
    badVer.header.msg_type = VSO_MSG_REQUEST_SNAPSHOT;
    ASSERT_EQ(vso_encode_packet(&badVer, buf.data(), buf.size(), &len), VSO_STATUS_OK);
    EXPECT_EQ(vso_decode_packet(buf.data(), len, &out), VSO_STATUS_ERR_VERSION_MISMATCH);

    // Unknown message type on encode & decode
    vso_message_t unknown{};
    unknown.header.msg_type = 0xFEu;
    EXPECT_EQ(vso_encode_packet(&unknown, buf.data(), buf.size(), &len), VSO_STATUS_ERR_UNKNOWN_MSG);

    const std::array<uint8_t, 6> unknownRaw = {VSO_PROTOCOL_VERSION, 0xFEu, 0u, 0u, 0u, 0u};
    EXPECT_EQ(vso_decode_packet(unknownRaw.data(), unknownRaw.size(), &out), VSO_STATUS_ERR_UNKNOWN_MSG);

    // Out-of-range UQ1.15 (> 0x8000) rejected on encode and decode
    vso_message_t badVol{};
    badVol.header.msg_type       = VSO_MSG_SET_DEVICE_VOLUME;
    badVol.body.set_volume.handle = 1u;
    badVol.body.set_volume.volume = static_cast<vso_uq1_15_t>(VSO_UQ1_15_ONE + 1u);
    EXPECT_EQ(vso_encode_packet(&badVol, buf.data(), buf.size(), &len), VSO_STATUS_ERR_BAD_PAYLOAD);

    const std::array<uint8_t, 10> badVolRaw = {
        VSO_PROTOCOL_VERSION, VSO_MSG_SET_DEVICE_VOLUME, 0u, 0u, 4u, 0u,
        1u, 0u, 0x01u, 0x80u // 0x8001 > 0x8000
    };
    EXPECT_EQ(vso_decode_packet(badVolRaw.data(), badVolRaw.size(), &out), VSO_STATUS_ERR_BAD_PAYLOAD);

    // Empty field_mask rejected for DEVICE_UPDATED
    vso_message_t emptyMask{};
    emptyMask.header.msg_type = VSO_MSG_DEVICE_UPDATED;
    emptyMask.body.device_updated.device_handle = 1u;
    emptyMask.body.device_updated.field_mask    = 0u;
    EXPECT_EQ(vso_encode_packet(&emptyMask, buf.data(), buf.size(), &len), VSO_STATUS_ERR_BAD_PAYLOAD);

    // Trailing garbage byte rejected
    const std::array<uint8_t, 7> trailingByte = {VSO_PROTOCOL_VERSION, VSO_MSG_REQUEST_SNAPSHOT, 0u, 0u, 1u, 0u, 0xFFu};
    EXPECT_EQ(vso_decode_packet(trailingByte.data(), trailingByte.size(), &out), VSO_STATUS_ERR_BAD_PAYLOAD);
}
