#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/wire_protocol/codec.h>

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

namespace
{

struct CaptureTx
{
    std::vector<vso_message_t> sent;
    vso_frame_decoder_t        rx_dec{};

    CaptureTx() { vso_frame_decoder_init(&rx_dec); }

    static void onPacket(const uint8_t *packet, size_t len, void *ud)
    {
        auto *self = static_cast<CaptureTx *>(ud);
        vso_message_t msg{};
        ASSERT_EQ(vso_decode_packet(packet, len, &msg), VSO_STATUS_OK);
        self->sent.push_back(msg);
    }

    static bool txFn(const uint8_t *frame, size_t len, void *ud)
    {
        auto *self = static_cast<CaptureTx *>(ud);
        vso_frame_decoder_feed(&self->rx_dec, frame, len, &CaptureTx::onPacket, self);
        return true;
    }
};

void feedMessage(vso_client_proto_t &proto, const vso_message_t &msg, uint32_t now_ms)
{
    uint8_t frame[VSO_MAX_ENCODED_FRAME_SIZE];
    size_t  frame_len = 0;
    ASSERT_EQ(vso_encode_message(&msg, frame, sizeof(frame), &frame_len), VSO_STATUS_OK);
    vso_client_proto_feed_bytes(&proto, frame, frame_len, now_ms);
}

vso_message_t makeDeviceAdded(
    uint16_t handle, const char *name, bool is_default, uint8_t vol_pct, bool muted = false)
{
    vso_message_t msg{};
    msg.header.version            = VSO_PROTOCOL_VERSION;
    msg.header.msg_type           = VSO_MSG_DEVICE_ADDED;
    msg.body.device_added.device_handle = handle;
    msg.body.device_added.state         = VSO_DEVICE_STATE_ACTIVE;
    msg.body.device_added.is_default    = is_default ? 1u : 0u;
    msg.body.device_added.volume        = vso_uq1_15_from_percent(vol_pct);
    msg.body.device_added.is_muted      = muted ? 1u : 0u;
    vso_copy_name(msg.body.device_added.name, &msg.body.device_added.name_len, name, std::strlen(name));
    return msg;
}

vso_message_t makeSessionAdded(
    uint16_t handle,
    uint16_t dev_handle,
    const char *name,
    uint8_t vol_pct,
    vso_control_capability_t cap = VSO_CONTROL_FULL)
{
    vso_message_t msg{};
    msg.header.version                   = VSO_PROTOCOL_VERSION;
    msg.header.msg_type                  = VSO_MSG_SESSION_ADDED;
    msg.body.session_added.session_handle = handle;
    msg.body.session_added.device_handle  = dev_handle;
    msg.body.session_added.state          = VSO_SESSION_STATE_ACTIVE;
    msg.body.session_added.control_capability = static_cast<uint8_t>(cap);
    msg.body.session_added.volume         = vso_uq1_15_from_percent(vol_pct);
    vso_copy_name(msg.body.session_added.name, &msg.body.session_added.name_len, name, std::strlen(name));
    return msg;
}

void performHandshakeAndSnapshot(
    vso_client_proto_t &proto,
    CaptureTx          &tx,
    uint32_t            now_ms)
{
    vso_client_proto_tick(&proto, now_ms);
    ASSERT_FALSE(tx.sent.empty());
    ASSERT_EQ(tx.sent.back().header.msg_type, VSO_MSG_CLIENT_HELLO);

    vso_message_t hello{};
    hello.header.version                         = VSO_PROTOCOL_VERSION;
    hello.header.msg_type                        = VSO_MSG_SERVER_HELLO;
    hello.body.server_hello.max_frame_size       = VSO_MAX_ENCODED_FRAME_SIZE;
    hello.body.server_hello.active_peak_period_ms = 50u;
    hello.body.server_hello.session_epoch        = 7u;
    feedMessage(proto, hello, now_ms + 5u);
    EXPECT_EQ(proto.link_state, VSO_LINK_SYNCING);

    vso_message_t begin{};
    begin.header.version                    = VSO_PROTOCOL_VERSION;
    begin.header.msg_type                   = VSO_MSG_SNAPSHOT_BEGIN;
    begin.body.snapshot_begin.snapshot_id   = 1u;
    begin.body.snapshot_begin.device_count  = 2u;
    begin.body.snapshot_begin.session_count = 2u;
    feedMessage(proto, begin, now_ms + 10u);

    /* Deliberately send non-default device first to verify deterministic default-first ordering. */
    feedMessage(proto, makeDeviceAdded(20u, "HDMI", false, 40u), now_ms + 12u);
    feedMessage(proto, makeDeviceAdded(10u, "Speakers", true, 80u), now_ms + 14u);
    feedMessage(proto, makeSessionAdded(101u, 10u, "Spotify", 60u), now_ms + 16u);
    feedMessage(proto, makeSessionAdded(102u, 10u, "ReadOnlyApp", 50u, VSO_CONTROL_UNSUPPORTED), now_ms + 18u);

    vso_message_t end{};
    end.header.version                = VSO_PROTOCOL_VERSION;
    end.header.msg_type               = VSO_MSG_SNAPSHOT_END;
    end.body.snapshot_end.snapshot_id = 1u;
    feedMessage(proto, end, now_ms + 20u);
    EXPECT_EQ(proto.link_state, VSO_LINK_READY);
}

TEST(ClientCoreTest, SnapshotOrderingAndSelectionPersistence)
{
    vso_client_state_t state;
    vso_client_state_init(&state);

    CaptureTx tx;
    vso_client_proto_t proto;
    vso_client_proto_init(&proto, &state, &CaptureTx::txFn, &tx);

    performHandshakeAndSnapshot(proto, tx, 100u);

    ASSERT_EQ(state.item_count, 4u);
    /* Order: Default device (10), its sessions (101, 102), then HDMI (20). */
    EXPECT_TRUE(state.items[0].is_device);
    EXPECT_EQ(state.items[0].handle, 10u);
    EXPECT_FALSE(state.items[1].is_device);
    EXPECT_EQ(state.items[1].handle, 101u);
    EXPECT_FALSE(state.items[2].is_device);
    EXPECT_EQ(state.items[2].handle, 102u);
    EXPECT_TRUE(state.items[3].is_device);
    EXPECT_EQ(state.items[3].handle, 20u);

    /* Move selection to Spotify (handle 101). */
    EXPECT_TRUE(vso_client_state_move_selection(&state, 1));
    vso_client_item_ref_t sel{};
    ASSERT_TRUE(vso_client_state_get_selected(&state, &sel));
    EXPECT_FALSE(sel.is_device);
    EXPECT_EQ(sel.handle, 101u);

    /* Make HDMI default -> Speakers & Spotify move down, but selection stays pinned to Spotify! */
    vso_message_t upd{};
    upd.header.version                 = VSO_PROTOCOL_VERSION;
    upd.header.msg_type                = VSO_MSG_DEVICE_UPDATED;
    upd.body.device_updated.device_handle = 20u;
    upd.body.device_updated.field_mask = VSO_DEV_FIELD_DEFAULT;
    upd.body.device_updated.is_default = 1u;
    feedMessage(proto, upd, 200u);

    ASSERT_TRUE(vso_client_state_get_selected(&state, &sel));
    EXPECT_FALSE(sel.is_device);
    EXPECT_EQ(sel.handle, 101u);
}

TEST(ClientCoreTest, PeakHoldDwellAndDecay)
{
    vso_client_state_t state;
    vso_client_state_init(&state);

    auto dev_msg = makeDeviceAdded(10u, "Speakers", true, 50u);
    EXPECT_TRUE(vso_client_state_apply_message(&state, &dev_msg));

    vso_message_t peak{};
    peak.header.version          = VSO_PROTOCOL_VERSION;
    peak.header.msg_type         = VSO_MSG_PEAK_BATCH;
    peak.body.peak_batch.count   = 1u;
    peak.body.peak_batch.entries[0].kind   = VSO_PEAK_TARGET_DEVICE;
    peak.body.peak_batch.entries[0].handle = 10u;
    peak.body.peak_batch.entries[0].peak   = VSO_UQ1_15_ONE;
    EXPECT_TRUE(vso_client_state_apply_message(&state, &peak));

    auto *dev = vso_client_state_find_device(&state, 10u);
    ASSERT_NE(dev, nullptr);
    EXPECT_EQ(dev->peak, VSO_UQ1_15_ONE);
    EXPECT_EQ(dev->peak_hold, VSO_UQ1_15_ONE);

    /* Drop instantaneous peak to 0; hold must remain latched during dwell window. */
    peak.body.peak_batch.entries[0].peak = 0u;
    EXPECT_TRUE(vso_client_state_apply_message(&state, &peak));
    EXPECT_FALSE(vso_client_state_tick_peaks(&state, 200u));
    EXPECT_EQ(dev->peak_hold, VSO_UQ1_15_ONE);

    /* Advance past dwell -> peak hold decays smoothly toward 0. */
    EXPECT_TRUE(vso_client_state_tick_peaks(&state, 400u));
    EXPECT_LT(dev->peak_hold, VSO_UQ1_15_ONE);
    EXPECT_GT(dev->peak_hold, 0u);
}

TEST(ClientCoreTest, VolumeCoalescingAndTimeoutReconnect)
{
    vso_client_state_t state;
    vso_client_state_init(&state);

    CaptureTx tx;
    vso_client_proto_t proto;
    vso_client_proto_init(&proto, &state, &CaptureTx::txFn, &tx);

    performHandshakeAndSnapshot(proto, tx, 100u);
    tx.sent.clear();

    /* Rapid spins inside 40 ms window coalesce into first immediate + one trailing TX. */
    vso_client_proto_request_volume(&proto, true, 10u, vso_uq1_15_from_percent(82u), 200u);
    vso_client_proto_request_volume(&proto, true, 10u, vso_uq1_15_from_percent(84u), 210u);
    vso_client_proto_request_volume(&proto, true, 10u, vso_uq1_15_from_percent(86u), 220u);

    /* Local optimistic mirror updates immediately to 86%. */
    EXPECT_EQ(vso_uq1_15_to_percent(vso_client_state_find_device(&state, 10u)->volume), 86u);
    ASSERT_EQ(tx.sent.size(), 1u);
    EXPECT_EQ(vso_uq1_15_to_percent(tx.sent[0].body.set_volume.volume), 82u);

    /* After throttle window elapses, tick flushes final coalesced 86%. */
    vso_client_proto_tick(&proto, 245u);
    ASSERT_EQ(tx.sent.size(), 2u);
    EXPECT_EQ(vso_uq1_15_to_percent(tx.sent[1].body.set_volume.volume), 86u);

    /* Silence past LINK_TIMEOUT_MS triggers reconnect & CLIENT_HELLO. */
    tx.sent.clear();
    EXPECT_TRUE(vso_client_proto_tick(&proto, 7000u));
    EXPECT_EQ(proto.link_state, VSO_LINK_HANDSHAKING);
    EXPECT_EQ(state.device_count, 0u);
    ASSERT_FALSE(tx.sent.empty());
    EXPECT_EQ(tx.sent.back().header.msg_type, VSO_MSG_CLIENT_HELLO);

    vso_client_diag_t diag{};
    vso_client_proto_get_diag(&proto, &diag);
    EXPECT_EQ(diag.reconnects, 1u);
}

TEST(ClientCoreTest, AppModesSettingsReadOnlyGuardAndSleep)
{
    vso_client_state_t state;
    vso_client_state_init(&state);

    CaptureTx tx;
    vso_client_proto_t proto;
    vso_client_proto_init(&proto, &state, &CaptureTx::txFn, &tx);

    vso_client_app_t app;
    vso_client_app_init(&app);

    performHandshakeAndSnapshot(proto, tx, 100u);
    tx.sent.clear();

    /* Navigate to ReadOnlyApp (index 2) -> volume/mute must be ignored. */
    vso_input_event_t ev{ VSO_INPUT_NAV_DELTA, 2 };
    auto act = vso_client_app_handle_input(&app, &proto, &ev, 300u);
    EXPECT_TRUE(act.ui_dirty);

    ev = { VSO_INPUT_VOL_DELTA, 3 };
    act = vso_client_app_handle_input(&app, &proto, &ev, 310u);
    EXPECT_FALSE(act.ui_dirty);
    EXPECT_TRUE(tx.sent.empty());

    ev = { VSO_INPUT_MUTE_PRESS, 0 };
    act = vso_client_app_handle_input(&app, &proto, &ev, 320u);
    EXPECT_FALSE(act.ui_dirty);
    EXPECT_TRUE(tx.sent.empty());

    /* Cycle modes to SETTINGS (3 presses: MIXER -> FOCUS -> FADER -> SETTINGS). */
    for (int i = 0; i < 3; ++i)
    {
        ev = { VSO_INPUT_MODE_PRESS, 0 };
        act = vso_client_app_handle_input(&app, &proto, &ev, 330u + static_cast<uint32_t>(i));
        EXPECT_TRUE(act.full_redraw);
    }
    EXPECT_EQ(app.mode, VSO_APP_MODE_SETTINGS);

    /* Change Peak Rate (row 0) from 50ms (idx 1) to 100ms (idx 2) -> sends SET_PEAK_PERIOD. */
    ev = { VSO_INPUT_VOL_DELTA, 1 };
    act = vso_client_app_handle_input(&app, &proto, &ev, 350u);
    EXPECT_TRUE(act.ui_dirty);
    EXPECT_EQ(vso_client_app_peak_period_ms(&app), 100u);
    ASSERT_EQ(tx.sent.size(), 1u);
    EXPECT_EQ(tx.sent[0].header.msg_type, VSO_MSG_SET_PEAK_PERIOD);
    EXPECT_EQ(tx.sent[0].body.set_peak_period.period_ms, 100u);

    /* Navigate to Backlight (row 2) and dim by 20%. */
    ev = { VSO_INPUT_NAV_DELTA, 2 };
    vso_client_app_handle_input(&app, &proto, &ev, 360u);
    ev = { VSO_INPUT_VOL_DELTA, -2 };
    act = vso_client_app_handle_input(&app, &proto, &ev, 370u);
    EXPECT_TRUE(act.backlight_changed);
    EXPECT_EQ(act.effective_backlight_pct, 80u);

    /* Long press Encoder 2 -> Sleep (0% backlight); next input wakes without changing mode! */
    ev = { VSO_INPUT_MODE_LONG_PRESS, 0 };
    act = vso_client_app_handle_input(&app, &proto, &ev, 400u);
    EXPECT_TRUE(app.display_sleeping);
    EXPECT_TRUE(act.backlight_changed);
    EXPECT_EQ(act.effective_backlight_pct, 0u);

    ev = { VSO_INPUT_MODE_PRESS, 0 };
    act = vso_client_app_handle_input(&app, &proto, &ev, 500u);
    EXPECT_FALSE(app.display_sleeping);
    EXPECT_EQ(app.mode, VSO_APP_MODE_SETTINGS);
    EXPECT_EQ(act.effective_backlight_pct, 80u);
}

TEST(ClientCoreTest, InstantDisconnectOnServerGoodbyeAndDtrDrop)
{
    vso_client_state_t state;
    vso_client_state_init(&state);

    CaptureTx tx;
    vso_client_proto_t proto;
    vso_client_proto_init(&proto, &state, &CaptureTx::txFn, &tx);

    performHandshakeAndSnapshot(proto, tx, 100u);
    ASSERT_EQ(proto.link_state, VSO_LINK_READY);
    ASSERT_GT(state.device_count, 0u);
    tx.sent.clear();

    /* 1. Explicit SERVER_GOODBYE disconnects immediately and clears state without waiting for timeout. */
    vso_message_t bye{};
    bye.header.version  = VSO_PROTOCOL_VERSION;
    bye.header.msg_type = VSO_MSG_SERVER_GOODBYE;
    feedMessage(proto, bye, 150u);

    EXPECT_EQ(proto.link_state, VSO_LINK_DISCONNECTED);
    EXPECT_EQ(state.device_count, 0u);
    EXPECT_EQ(proto.diag.reconnects, 1u);

    /* Immediate hello request (e.g. USB DTR rising edge) sends CLIENT_HELLO right away. */
    EXPECT_TRUE(vso_client_proto_request_hello_now(&proto, 155u));
    EXPECT_EQ(proto.link_state, VSO_LINK_HANDSHAKING);
    ASSERT_EQ(tx.sent.size(), 1u);
    EXPECT_EQ(tx.sent[0].header.msg_type, VSO_MSG_CLIENT_HELLO);

    /* 2. Re-sync, then simulate hardware DTR drop via vso_client_proto_notify_link_down(). */
    performHandshakeAndSnapshot(proto, tx, 200u);
    ASSERT_EQ(proto.link_state, VSO_LINK_READY);
    ASSERT_GT(state.device_count, 0u);

    EXPECT_TRUE(vso_client_proto_notify_link_down(&proto, 250u));
    EXPECT_EQ(proto.link_state, VSO_LINK_DISCONNECTED);
    EXPECT_EQ(state.device_count, 0u);
    EXPECT_EQ(proto.diag.reconnects, 2u);

    /* Idempotent when already disconnected. */
    EXPECT_FALSE(vso_client_proto_notify_link_down(&proto, 260u));
    EXPECT_EQ(proto.diag.reconnects, 2u);
}

} // namespace
