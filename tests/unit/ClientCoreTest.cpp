/**
 * @file ClientCoreTest.cpp
 * @brief Unit tests for client_core state mirror, protocol engine, and app
 *        controller.
 */

/* ==== Application Includes ================================================ */
#include "FakeVmx.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/client_core/client_app.h>
#include <vmxdeck/client_core/client_proto.h>
#include <vmxdeck/client_core/client_state.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/server/ServerSession.h>
#include <vmxdeck/server/VmxBridge.h>
#include <vmxdeck/server_transport/InMemoryTransport.h>
#include <vmxdeck/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

/* ==== Internal Types ====================================================== */

namespace
{

struct CaptureTx
{
    std::vector<vmxDeckMessage_t> sent;
    vmxDeckFrameDecoder_t         rxDec{};

    CaptureTx()
    {
        vmxDeckFrameDecoderInit(&rxDec);
    }

    static void onPacket(
        const uint8_t *pPacket,
        size_t         len,
        void          *pUd
    )
    {
        auto            *pSelf = static_cast<CaptureTx *>(pUd);
        vmxDeckMessage_t msg{};
        ASSERT_EQ(vmxDeckDecodePacket(pPacket, len, &msg), VMXDECK_STATUS_OK);
        pSelf->sent.push_back(msg);
    }

    static bool txFn(
        const uint8_t *pFrame,
        size_t         len,
        void          *pUd
    )
    {
        auto *pSelf = static_cast<CaptureTx *>(pUd);
        vmxDeckFrameDecoderFeed(
            &pSelf->rxDec, pFrame, len, &CaptureTx::onPacket, pSelf
        );
        return true;
    }
};

/* ==== Static Function Implementations ===================================== */

void
feedMessage
(
    vmxDeckClientProto_t   &proto,
    const vmxDeckMessage_t &msg,
    uint32_t                nowMs
)
{
    uint8_t frame[VMXDECK_MAX_ENCODED_FRAME_SIZE];
    size_t  frameLen = 0U;
    ASSERT_EQ(
        vmxDeckEncodeMessage(&msg, frame, sizeof(frame), &frameLen),
        VMXDECK_STATUS_OK
    );
    vmxDeckClientProtoFeedBytes(&proto, frame, frameLen, nowMs);
}

vmxDeckMessage_t
makeDeviceAdded
(
    uint16_t    handle,
    const char *pName,
    bool        bIsDefault,
    uint8_t     volPct,
    bool        bMuted = false
)
{
    vmxDeckMessage_t msg{};
    msg.header.version                = VMXDECK_PROTOCOL_VERSION;
    msg.header.msgType                = VMXDECK_MSG_DEVICE_ADDED;
    msg.body.deviceAdded.deviceHandle = handle;
    msg.body.deviceAdded.state        = VMXDECK_DEVICE_STATE_ACTIVE;
    msg.body.deviceAdded.bIsDefault   = bIsDefault ? 1U : 0U;
    msg.body.deviceAdded.volume       = vmxDeckUq115FromPercent(volPct);
    msg.body.deviceAdded.bIsMuted     = bMuted ? 1U : 0U;
    vmxDeckCopyName(
        msg.body.deviceAdded.name, &msg.body.deviceAdded.nameLen, pName,
        std::strlen(pName)
    );
    return msg;
}

vmxDeckMessage_t
makeSessionAdded
(
    uint16_t                   handle,
    uint16_t                   devHandle,
    const char                *pName,
    uint8_t                    volPct,
    vmxDeckControlCapability_t cap = VMXDECK_CONTROL_FULL
)
{
    vmxDeckMessage_t msg{};
    msg.header.version                      = VMXDECK_PROTOCOL_VERSION;
    msg.header.msgType                      = VMXDECK_MSG_SESSION_ADDED;
    msg.body.sessionAdded.sessionHandle     = handle;
    msg.body.sessionAdded.deviceHandle      = devHandle;
    msg.body.sessionAdded.state             = VMXDECK_SESSION_STATE_ACTIVE;
    msg.body.sessionAdded.controlCapability = static_cast<uint8_t>(cap);
    msg.body.sessionAdded.volume            = vmxDeckUq115FromPercent(volPct);
    vmxDeckCopyName(
        msg.body.sessionAdded.name, &msg.body.sessionAdded.nameLen, pName,
        std::strlen(pName)
    );
    return msg;
}

vmxDeckMessage_t
makeDeviceVolume
(
    uint16_t handle,
    uint8_t  volPct
)
{
    vmxDeckMessage_t msg{};
    msg.header.version                  = VMXDECK_PROTOCOL_VERSION;
    msg.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
    msg.body.deviceUpdated.deviceHandle = handle;
    msg.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_VOLUME;
    msg.body.deviceUpdated.volume       = vmxDeckUq115FromPercent(volPct);
    return msg;
}

uint8_t
devicePct
(
    vmxDeckClientState_t &state,
    uint16_t              handle
)
{
    return vmxDeckUq115ToPercent(
        vmxDeckClientStateFindDevice(&state, handle)->volume
    );
}

void
performHandshakeAndSnapshot
(
    vmxDeckClientProto_t &proto,
    CaptureTx            &tx,
    uint32_t              nowMs
)
{
    vmxDeckClientProtoTick(&proto, nowMs);
    ASSERT_FALSE(tx.sent.empty());
    ASSERT_EQ(tx.sent.back().header.msgType, VMXDECK_MSG_CLIENT_HELLO);

    vmxDeckMessage_t hello{};
    hello.header.version                      = VMXDECK_PROTOCOL_VERSION;
    hello.header.msgType                      = VMXDECK_MSG_SERVER_HELLO;
    hello.body.serverHello.maxFrameSize       = VMXDECK_MAX_ENCODED_FRAME_SIZE;
    hello.body.serverHello.activePeakPeriodMs = 50U;
    hello.body.serverHello.sessionEpoch       = 7U;
    feedMessage(proto, hello, nowMs + 5U);
    EXPECT_EQ(proto.linkState, VMXDECK_LINK_SYNCING);

    vmxDeckMessage_t begin{};
    begin.header.version                  = VMXDECK_PROTOCOL_VERSION;
    begin.header.msgType                  = VMXDECK_MSG_SNAPSHOT_BEGIN;
    begin.body.snapshotBegin.snapshotId   = 1U;
    begin.body.snapshotBegin.deviceCount  = 2U;
    begin.body.snapshotBegin.sessionCount = 2U;
    feedMessage(proto, begin, nowMs + 10U);

    // Deliberately send non-default device first to verify deterministic
    // default-first ordering.
    feedMessage(proto, makeDeviceAdded(20U, "HDMI", false, 40U), nowMs + 12U);
    feedMessage(
        proto, makeDeviceAdded(10U, "Speakers", true, 80U), nowMs + 14U
    );
    feedMessage(
        proto, makeSessionAdded(101U, 10U, "Spotify", 60U), nowMs + 16U
    );
    feedMessage(
        proto,
        makeSessionAdded(
            102U, 10U, "ReadOnlyApp", 50U, VMXDECK_CONTROL_UNSUPPORTED
        ),
        nowMs + 18U
    );

    vmxDeckMessage_t end{};
    end.header.version              = VMXDECK_PROTOCOL_VERSION;
    end.header.msgType              = VMXDECK_MSG_SNAPSHOT_END;
    end.body.snapshotEnd.snapshotId = 1U;
    feedMessage(proto, end, nowMs + 20U);
    EXPECT_EQ(proto.linkState, VMXDECK_LINK_READY);
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    ClientCoreTest,
    SnapshotOrderingAndSelectionPersistence
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);

    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);

    performHandshakeAndSnapshot(proto, tx, 100U);

    ASSERT_EQ(state.itemCount, 4U);
    // Order: Default device (10), its sessions (101, 102), then HDMI (20).
    EXPECT_TRUE(state.items[0].bIsDevice);
    EXPECT_EQ(state.items[0].handle, 10U);
    EXPECT_FALSE(state.items[1].bIsDevice);
    EXPECT_EQ(state.items[1].handle, 101U);
    EXPECT_FALSE(state.items[2].bIsDevice);
    EXPECT_EQ(state.items[2].handle, 102U);
    EXPECT_TRUE(state.items[3].bIsDevice);
    EXPECT_EQ(state.items[3].handle, 20U);

    // Move selection to Spotify (handle 101).
    EXPECT_TRUE(vmxDeckClientStateMoveSelection(&state, 1));
    vmxDeckClientItemRef_t sel{};
    ASSERT_TRUE(vmxDeckClientStateGetSelected(&state, &sel));
    EXPECT_FALSE(sel.bIsDevice);
    EXPECT_EQ(sel.handle, 101U);

    // Make HDMI default -> Speakers & Spotify move down, but selection stays
    // pinned to Spotify!
    vmxDeckMessage_t upd{};
    upd.header.version                  = VMXDECK_PROTOCOL_VERSION;
    upd.header.msgType                  = VMXDECK_MSG_DEVICE_UPDATED;
    upd.body.deviceUpdated.deviceHandle = 20U;
    upd.body.deviceUpdated.fieldMask    = VMXDECK_DEV_FIELD_DEFAULT;
    upd.body.deviceUpdated.bIsDefault   = 1U;
    feedMessage(proto, upd, 200U);

    ASSERT_TRUE(vmxDeckClientStateGetSelected(&state, &sel));
    EXPECT_FALSE(sel.bIsDevice);
    EXPECT_EQ(sel.handle, 101U);
}

TEST(
    ClientCoreTest,
    PeakHoldDwellAndDecay
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);

    const auto devMsg = makeDeviceAdded(10U, "Speakers", true, 50U);
    EXPECT_TRUE(vmxDeckClientStateApplyMessage(&state, &devMsg));

    vmxDeckMessage_t peak{};
    peak.header.version                   = VMXDECK_PROTOCOL_VERSION;
    peak.header.msgType                   = VMXDECK_MSG_PEAK_BATCH;
    peak.body.peakBatch.count             = 1U;
    peak.body.peakBatch.entries[0].kind   = VMXDECK_PEAK_TARGET_DEVICE;
    peak.body.peakBatch.entries[0].handle = 10U;
    peak.body.peakBatch.entries[0].peak   = VMXDECK_UQ1_15_ONE;
    EXPECT_TRUE(vmxDeckClientStateApplyMessage(&state, &peak));

    auto *pDev = vmxDeckClientStateFindDevice(&state, 10U);
    ASSERT_NE(pDev, nullptr);
    EXPECT_EQ(pDev->peak, VMXDECK_UQ1_15_ONE);
    EXPECT_EQ(pDev->peakHold, VMXDECK_UQ1_15_ONE);

    // Drop instantaneous peak to 0; hold must remain latched during dwell.
    peak.body.peakBatch.entries[0].peak = 0U;
    EXPECT_TRUE(vmxDeckClientStateApplyMessage(&state, &peak));
    EXPECT_FALSE(vmxDeckClientStateTickPeaks(&state, 200U));
    EXPECT_EQ(pDev->peakHold, VMXDECK_UQ1_15_ONE);

    // Advance past dwell -> peak hold decays smoothly toward 0.
    EXPECT_TRUE(vmxDeckClientStateTickPeaks(&state, 400U));
    EXPECT_LT(pDev->peakHold, VMXDECK_UQ1_15_ONE);
    EXPECT_GT(pDev->peakHold, 0U);
}

TEST(
    ClientCoreTest,
    VolumeCoalescingAndTimeoutReconnect
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);

    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);

    performHandshakeAndSnapshot(proto, tx, 100U);
    tx.sent.clear();

    // Rapid spins inside 40 ms window coalesce into immediate + trailing TX.
    vmxDeckClientProtoRequestVolume(
        &proto, true, 10U, vmxDeckUq115FromPercent(82U), 200U
    );
    vmxDeckClientProtoRequestVolume(
        &proto, true, 10U, vmxDeckUq115FromPercent(84U), 210U
    );
    vmxDeckClientProtoRequestVolume(
        &proto, true, 10U, vmxDeckUq115FromPercent(86U), 220U
    );

    // Local optimistic mirror updates immediately to 86%.
    EXPECT_EQ(
        vmxDeckUq115ToPercent(
            vmxDeckClientStateFindDevice(&state, 10U)->volume
        ),
        86U
    );
    ASSERT_EQ(tx.sent.size(), 1U);
    EXPECT_EQ(vmxDeckUq115ToPercent(tx.sent[0].body.setVolume.volume), 82U);

    // After throttle window elapses, tick flushes final coalesced 86%.
    vmxDeckClientProtoTick(&proto, 245U);
    ASSERT_EQ(tx.sent.size(), 2U);
    EXPECT_EQ(vmxDeckUq115ToPercent(tx.sent[1].body.setVolume.volume), 86U);

    // Silence past LINK_TIMEOUT_MS triggers reconnect & CLIENT_HELLO.
    tx.sent.clear();
    EXPECT_TRUE(vmxDeckClientProtoTick(&proto, 7000U));
    EXPECT_EQ(proto.linkState, VMXDECK_LINK_HANDSHAKING);
    EXPECT_EQ(state.deviceCount, 0U);
    ASSERT_FALSE(tx.sent.empty());
    EXPECT_EQ(tx.sent.back().header.msgType, VMXDECK_MSG_CLIENT_HELLO);

    vmxDeckClientDiag_t diag{};
    vmxDeckClientProtoGetDiag(&proto, &diag);
    EXPECT_EQ(diag.reconnects, 1U);
}

TEST(
    ClientCoreTest,
    VolumeHoldKeepsLocalValueAgainstStaleEchoes
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);
    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);
    performHandshakeAndSnapshot(proto, tx, 100U);

    // The user drags Speakers (80%) down to 70%; the host's echoes of the
    // earlier values arrive while the gesture is still going.
    vmxDeckClientProtoRequestVolume(
        &proto, true, 10U, vmxDeckUq115FromPercent(75U), 200U
    );
    vmxDeckClientProtoRequestVolume(
        &proto, true, 10U, vmxDeckUq115FromPercent(70U), 210U
    );
    feedMessage(proto, makeDeviceVolume(10U, 75U), 220U);
    EXPECT_EQ(devicePct(state, 10U), 70U)
        << "a stale echo must not pull the control back";

    // Another device's update is not held.
    feedMessage(proto, makeDeviceVolume(20U, 55U), 225U);
    EXPECT_EQ(devicePct(state, 20U), 55U);

    // The echo of the held value ends the hold; later host changes show.
    vmxDeckClientProtoTick(&proto, 260U);
    feedMessage(proto, makeDeviceVolume(10U, 70U), 270U);
    EXPECT_FALSE(proto.bVolHeld);
    feedMessage(proto, makeDeviceVolume(10U, 30U), 280U);
    EXPECT_EQ(devicePct(state, 10U), 30U);
}

TEST(
    ClientCoreTest,
    VolumeHoldTimesOutToTheHostsValue
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);
    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);
    performHandshakeAndSnapshot(proto, tx, 100U);

    // The host settles somewhere else (it clamped, or another client won).
    vmxDeckClientProtoRequestVolume(
        &proto, true, 10U, vmxDeckUq115FromPercent(90U), 200U
    );
    feedMessage(proto, makeDeviceVolume(10U, 85U), 220U);
    EXPECT_EQ(devicePct(state, 10U), 90U);

    const uint32_t revision = state.revision;
    EXPECT_FALSE(
        vmxDeckClientProtoTick(&proto, 200U + VMXDECK_CLIENT_VOL_HOLD_MS - 1U)
    );
    EXPECT_EQ(devicePct(state, 10U), 90U);
    EXPECT_TRUE(
        vmxDeckClientProtoTick(&proto, 200U + VMXDECK_CLIENT_VOL_HOLD_MS)
    );
    EXPECT_EQ(devicePct(state, 10U), 85U)
        << "after the hold the host's value wins";
    EXPECT_NE(state.revision, revision);
}

TEST(
    ClientCoreTest,
    EncoderDetentsBuildOnTheLocalValueNotLateEchoes
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);
    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);
    performHandshakeAndSnapshot(proto, tx, 100U);

    vmxDeckClientApp_t app{};
    vmxDeckClientAppInit(&app);
    const uint8_t step = vmxDeckClientAppVolStepPct(&app);

    // Speakers is selected first (default device). Turn down one detent at
    // a time, with each echo arriving a detent late, as over a slow link.
    uint32_t      now   = 200U;
    const uint8_t start = devicePct(state, 10U);
    for (int i = 1; i <= 5; ++i)
    {
        const vmxDeckInputEvent_t ev{
            .kind  = VMXDECK_INPUT_VOL_DELTA,
            .delta = -1,
        };
        (void)vmxDeckClientAppHandleInput(&app, &proto, &ev, now);
        if (i > 1)
        {
            feedMessage(
                proto,
                makeDeviceVolume(
                    10U, static_cast<uint8_t>(start - (step * (i - 1)))
                ),
                now + 1U
            );
        }
        now += 50U;
        vmxDeckClientProtoTick(&proto, now);
    }
    EXPECT_EQ(devicePct(state, 10U), start - (step * 5))
        << "no detent lost to a late echo";
}

TEST(
    ClientCoreTest,
    AppModesSettingsReadOnlyGuardAndSleep
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);

    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);

    vmxDeckClientApp_t app{};
    vmxDeckClientAppInit(&app);

    performHandshakeAndSnapshot(proto, tx, 100U);
    tx.sent.clear();

    // Navigate to ReadOnlyApp (index 2) -> volume/mute must be ignored.
    vmxDeckInputEvent_t ev{.kind = VMXDECK_INPUT_NAV_DELTA, .delta = 2};
    auto act = vmxDeckClientAppHandleInput(&app, &proto, &ev, 300U);
    EXPECT_TRUE(act.bUiDirty);

    ev  = {.kind = VMXDECK_INPUT_VOL_DELTA, .delta = 3};
    act = vmxDeckClientAppHandleInput(&app, &proto, &ev, 310U);
    EXPECT_FALSE(act.bUiDirty);
    EXPECT_TRUE(tx.sent.empty());

    ev  = {.kind = VMXDECK_INPUT_MUTE_PRESS, .delta = 0};
    act = vmxDeckClientAppHandleInput(&app, &proto, &ev, 320U);
    EXPECT_FALSE(act.bUiDirty);
    EXPECT_TRUE(tx.sent.empty());

    // Cycle modes to SETTINGS (3 presses: MIXER -> FOCUS -> FADER -> SETTINGS).
    for (int i = 0; i < 3; ++i)
    {
        ev  = {.kind = VMXDECK_INPUT_MODE_PRESS, .delta = 0};
        act = vmxDeckClientAppHandleInput(
            &app, &proto, &ev, 330U + static_cast<uint32_t>(i)
        );
        EXPECT_TRUE(act.bFullRedraw);
    }
    EXPECT_EQ(app.mode, VMXDECK_APP_MODE_SETTINGS);

    // Change Peak Rate (row 0) from 50ms (idx 1) to 100ms (idx 2).
    ev  = {.kind = VMXDECK_INPUT_VOL_DELTA, .delta = 1};
    act = vmxDeckClientAppHandleInput(&app, &proto, &ev, 350U);
    EXPECT_TRUE(act.bUiDirty);
    EXPECT_EQ(vmxDeckClientAppPeakPeriodMs(&app), 100U);
    ASSERT_EQ(tx.sent.size(), 1U);
    EXPECT_EQ(tx.sent[0].header.msgType, VMXDECK_MSG_SET_PEAK_PERIOD);
    EXPECT_EQ(tx.sent[0].body.setPeakPeriod.periodMs, 100U);

    // Navigate to Backlight (row 2) and dim by 20%.
    ev = {.kind = VMXDECK_INPUT_NAV_DELTA, .delta = 2};
    vmxDeckClientAppHandleInput(&app, &proto, &ev, 360U);
    ev  = {.kind = VMXDECK_INPUT_VOL_DELTA, .delta = -2};
    act = vmxDeckClientAppHandleInput(&app, &proto, &ev, 370U);
    EXPECT_TRUE(act.bBacklightChanged);
    EXPECT_EQ(act.effectiveBacklightPct, 80U);

    // Long press Encoder 2 -> Sleep (0% backlight); next input wakes without
    // changing mode!
    ev  = {.kind = VMXDECK_INPUT_MODE_LONG_PRESS, .delta = 0};
    act = vmxDeckClientAppHandleInput(&app, &proto, &ev, 400U);
    EXPECT_TRUE(app.bDisplaySleeping);
    EXPECT_TRUE(act.bBacklightChanged);
    EXPECT_EQ(act.effectiveBacklightPct, 0U);

    ev  = {.kind = VMXDECK_INPUT_MODE_PRESS, .delta = 0};
    act = vmxDeckClientAppHandleInput(&app, &proto, &ev, 500U);
    EXPECT_FALSE(app.bDisplaySleeping);
    EXPECT_EQ(app.mode, VMXDECK_APP_MODE_SETTINGS);
    EXPECT_EQ(act.effectiveBacklightPct, 80U);
}

TEST(
    ClientCoreTest,
    InstantDisconnectOnServerGoodbyeAndDtrDrop
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);

    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);

    performHandshakeAndSnapshot(proto, tx, 100U);
    ASSERT_EQ(proto.linkState, VMXDECK_LINK_READY);
    ASSERT_GT(state.deviceCount, 0U);
    tx.sent.clear();

    // 1. Explicit SERVER_GOODBYE disconnects immediately and clears state.
    vmxDeckMessage_t bye{};
    bye.header.version = VMXDECK_PROTOCOL_VERSION;
    bye.header.msgType = VMXDECK_MSG_SERVER_GOODBYE;
    feedMessage(proto, bye, 150U);

    EXPECT_EQ(proto.linkState, VMXDECK_LINK_DISCONNECTED);
    EXPECT_EQ(state.deviceCount, 0U);
    EXPECT_EQ(proto.diag.reconnects, 1U);

    // Immediate hello request (e.g. USB DTR rising edge) sends CLIENT_HELLO.
    EXPECT_TRUE(vmxDeckClientProtoRequestHelloNow(&proto, 155U));
    EXPECT_EQ(proto.linkState, VMXDECK_LINK_HANDSHAKING);
    ASSERT_EQ(tx.sent.size(), 1U);
    EXPECT_EQ(tx.sent[0].header.msgType, VMXDECK_MSG_CLIENT_HELLO);

    // 2. Re-sync, then simulate hardware DTR drop.
    performHandshakeAndSnapshot(proto, tx, 200U);
    ASSERT_EQ(proto.linkState, VMXDECK_LINK_READY);
    ASSERT_GT(state.deviceCount, 0U);

    EXPECT_TRUE(vmxDeckClientProtoNotifyLinkDown(&proto, 250U));
    EXPECT_EQ(proto.linkState, VMXDECK_LINK_DISCONNECTED);
    EXPECT_EQ(state.deviceCount, 0U);
    EXPECT_EQ(proto.diag.reconnects, 2U);

    // Idempotent when already disconnected.
    EXPECT_FALSE(vmxDeckClientProtoNotifyLinkDown(&proto, 260U));
    EXPECT_EQ(proto.diag.reconnects, 2U);
}

TEST(
    ClientCoreTest,
    SessionAndDeviceUpdateRemovalAndDirectProtoCommands
)
{
    vmxDeckClientState_t state{};
    vmxDeckClientStateInit(&state);

    CaptureTx            tx;
    vmxDeckClientProto_t proto{};
    vmxDeckClientProtoInit(&proto, &state, &CaptureTx::txFn, &tx);

    vmxDeckClientApp_t app{};
    vmxDeckClientAppInit(&app);

    performHandshakeAndSnapshot(proto, tx, 100U);
    tx.sent.clear();

    // Verify const lookups before/after SESSION_UPDATED delta.
    EXPECT_EQ(vmxDeckClientStateFindDeviceConst(&state, 9999U), nullptr);
    EXPECT_EQ(vmxDeckClientStateFindSessionConst(&state, 9999U), nullptr);
    ASSERT_NE(vmxDeckClientStateFindDeviceConst(&state, 10U), nullptr);

    vmxDeckMessage_t sessUpd{};
    sessUpd.header.version                    = VMXDECK_PROTOCOL_VERSION;
    sessUpd.header.msgType                    = VMXDECK_MSG_SESSION_UPDATED;
    sessUpd.body.sessionUpdated.sessionHandle = 101U;
    sessUpd.body.sessionUpdated.fieldMask     = static_cast<uint8_t>(
        static_cast<unsigned int>(VMXDECK_SESS_FIELD_VOLUME) |
        static_cast<unsigned int>(VMXDECK_SESS_FIELD_MUTE) |
        static_cast<unsigned int>(VMXDECK_SESS_FIELD_STATE) |
        static_cast<unsigned int>(VMXDECK_SESS_FIELD_CONTROL_CAPABILITY) |
        static_cast<unsigned int>(VMXDECK_SESS_FIELD_NAME)
    );
    sessUpd.body.sessionUpdated.volume   = vmxDeckUq115FromPercent(35U);
    sessUpd.body.sessionUpdated.bIsMuted = 1U;
    sessUpd.body.sessionUpdated.state    = VMXDECK_SESSION_STATE_INACTIVE;
    sessUpd.body.sessionUpdated.controlCapability =
        VMXDECK_CONTROL_PENDING_AUTH;
    vmxDeckCopyName(
        sessUpd.body.sessionUpdated.name, &sessUpd.body.sessionUpdated.nameLen,
        "Spotify Beta", 12U
    );
    feedMessage(proto, sessUpd, 200U);

    const auto *pSessConst = vmxDeckClientStateFindSessionConst(&state, 101U);
    ASSERT_NE(pSessConst, nullptr);
    EXPECT_EQ(vmxDeckUq115ToPercent(pSessConst->volume), 35U);
    EXPECT_EQ(pSessConst->bIsMuted, 1U);
    EXPECT_EQ(pSessConst->state, VMXDECK_SESSION_STATE_INACTIVE);
    EXPECT_EQ(pSessConst->controlCapability, VMXDECK_CONTROL_PENDING_AUTH);
    EXPECT_STREQ(pSessConst->name, "Spotify Beta");

    // Remove session 102 and device 20; remaining device 10 and session 101
    // stay intact and selected.
    vmxDeckMessage_t sessRem{};
    sessRem.header.version                    = VMXDECK_PROTOCOL_VERSION;
    sessRem.header.msgType                    = VMXDECK_MSG_SESSION_REMOVED;
    sessRem.body.sessionRemoved.sessionHandle = 102U;
    feedMessage(proto, sessRem, 210U);
    EXPECT_EQ(state.sessionCount, 1U);

    vmxDeckMessage_t devRem{};
    devRem.header.version                  = VMXDECK_PROTOCOL_VERSION;
    devRem.header.msgType                  = VMXDECK_MSG_DEVICE_REMOVED;
    devRem.body.deviceRemoved.deviceHandle = 20U;
    feedMessage(proto, devRem, 220U);
    EXPECT_EQ(state.deviceCount, 1U);
    EXPECT_EQ(state.itemCount, 2U);
    EXPECT_TRUE(state.bHasSelection);

    // Direct mute command updates optimistic local mirror + transmits frame.
    ASSERT_TRUE(vmxDeckClientProtoSendMute(&proto, true, 10U, true));
    EXPECT_EQ(vmxDeckClientStateFindDeviceConst(&state, 10U)->bIsMuted, 1U);
    ASSERT_FALSE(tx.sent.empty());
    EXPECT_EQ(tx.sent.back().header.msgType, VMXDECK_MSG_SET_DEVICE_MUTE);
    tx.sent.clear();

    // Cycle to SETTINGS -> RESYNC (row 3) -> short mute press sends
    // REQUEST_SNAPSHOT.
    for (int i = 0; i < 3; ++i)
    {
        const vmxDeckInputEvent_t modeEv{
            .kind  = VMXDECK_INPUT_MODE_PRESS,
            .delta = 0,
        };
        (void)vmxDeckClientAppHandleInput(
            &app, &proto, &modeEv, 230U + static_cast<uint32_t>(i)
        );
    }
    ASSERT_EQ(app.mode, VMXDECK_APP_MODE_SETTINGS);

    const vmxDeckInputEvent_t navResync{
        .kind  = VMXDECK_INPUT_NAV_DELTA,
        .delta = 3,
    };
    (void)vmxDeckClientAppHandleInput(&app, &proto, &navResync, 240U);
    const vmxDeckInputEvent_t triggerResync{
        .kind  = VMXDECK_INPUT_MUTE_PRESS,
        .delta = 0,
    };
    const auto resyncAct =
        vmxDeckClientAppHandleInput(&app, &proto, &triggerResync, 245U);
    EXPECT_TRUE(resyncAct.bUiDirty);
    ASSERT_FALSE(tx.sent.empty());
    EXPECT_EQ(tx.sent.back().header.msgType, VMXDECK_MSG_REQUEST_SNAPSHOT);
    tx.sent.clear();

    // Cycle to DIAGNOSTICS -> toggle page scroll -> mute press sends PING.
    const vmxDeckInputEvent_t diagModeEv{
        .kind  = VMXDECK_INPUT_MODE_PRESS,
        .delta = 0,
    };
    (void)vmxDeckClientAppHandleInput(&app, &proto, &diagModeEv, 250U);
    ASSERT_EQ(app.mode, VMXDECK_APP_MODE_DIAGNOSTICS);

    const vmxDeckInputEvent_t diagDown{
        .kind  = VMXDECK_INPUT_NAV_DELTA,
        .delta = 1,
    };
    EXPECT_TRUE(
        vmxDeckClientAppHandleInput(&app, &proto, &diagDown, 255U).bUiDirty
    );
    EXPECT_EQ(app.diagScroll, 1U);
    const vmxDeckInputEvent_t diagUp{
        .kind  = VMXDECK_INPUT_NAV_DELTA,
        .delta = -1,
    };
    EXPECT_TRUE(
        vmxDeckClientAppHandleInput(&app, &proto, &diagUp, 260U).bUiDirty
    );
    EXPECT_EQ(app.diagScroll, 0U);

    const vmxDeckInputEvent_t diagPing{
        .kind  = VMXDECK_INPUT_MUTE_PRESS,
        .delta = 0,
    };
    EXPECT_TRUE(
        vmxDeckClientAppHandleInput(&app, &proto, &diagPing, 300U).bUiDirty
    );
    ASSERT_FALSE(tx.sent.empty());
    EXPECT_EQ(tx.sent.back().header.msgType, VMXDECK_MSG_PING);
    EXPECT_EQ(tx.sent.back().body.pingPong.timestampMs, 300U);

    vmxDeckMessage_t pong{};
    pong.header.version            = VMXDECK_PROTOCOL_VERSION;
    pong.header.msgType            = VMXDECK_MSG_PONG;
    pong.body.pingPong.timestampMs = 300U;
    feedMessage(proto, pong, 312U);
    EXPECT_EQ(proto.diag.lastRttMs, 12U);
}

TEST(
    ClientCoreTest,
    InProcessC11ClientInteropsWithCppServerSession
)
{
    using namespace std::chrono_literals;
    using vmxdeck::server::ServerSession;
    using vmxdeck::server::ServerSessionConfig;
    using vmxdeck::server::VmxBridge;
    using vmxdeck::server_transport::InMemoryTransport;
    using vmxdeck::server_transport::TransportCallbacks;
    using vmxdeck::testing::FakeAudioDevice;
    using vmxdeck::testing::FakeAudioSession;
    using vmxdeck::testing::FakeVolumeMixer;

    const auto pMixer = std::make_shared<FakeVolumeMixer>();
    const auto pDev =
        std::make_shared<FakeAudioDevice>("Monitors", true, 0.70F, false);
    const auto pSess =
        std::make_shared<FakeAudioSession>("DAW", 4444U, 0.50F, false);
    pDev->addFakeSession("daw", pSess);
    pMixer->addFakeDevice("mon", pDev);

    auto [pServerTransport, pClientTransport] = InMemoryTransport::createPair();
    pClientTransport->setMaxReceiveChunkSize(1U);

    const auto pBridge = std::make_shared<VmxBridge>(
        std::make_shared<vmxdeck::mixer_host::MixerHost>(pMixer)
    );
    ServerSessionConfig srvCfg;
    srvCfg.defaultPeakPeriod = 0ms;
    srvCfg.heartbeatTimeout  = 0ms;

    ServerSession server(pServerTransport, pBridge, srvCfg);

    std::mutex              rxMutex;
    std::condition_variable rxCv;
    std::vector<uint8_t>    rxPending;
    vmxDeckClientState_t    state{};
    vmxDeckClientStateInit(&state);
    vmxDeckClientProto_t proto{};
    vmxDeckClientApp_t   app{};
    vmxDeckClientAppInit(&app);

    struct TransportCtx
    {
        std::shared_ptr<InMemoryTransport> pTransport;
    } txCtx{pClientTransport};

    const auto c11Tx = [](const uint8_t *pFrame, size_t frameLen,
                          void *pUd) -> bool
    {
        const auto *pCtx = static_cast<const TransportCtx *>(pUd);
        return pCtx->pTransport->send(
            std::span<const uint8_t>(pFrame, frameLen)
        );
    };

    vmxDeckClientProtoInit(&proto, &state, c11Tx, &txCtx);

    pClientTransport->setCallbacks(
        TransportCallbacks{
            .onConnected    = [] {},
            .onDisconnected = [](const std::string &) {},
            .onBytesReceived =
                [&](std::span<const uint8_t> data)
            {
                {
                    const std::scoped_lock lock(rxMutex);
                    rxPending.insert(rxPending.end(), data.begin(), data.end());
                }
                rxCv.notify_all();
            },
        }
    );

    uint32_t   clockMs   = 100U;
    const auto pumpUntil = [&](const auto &pred) -> bool
    {
        const auto deadline = std::chrono::steady_clock::now() + 2000ms;
        while (!pred())
        {
            std::vector<uint8_t> chunk;
            {
                std::unique_lock<std::mutex> lock(rxMutex);
                if (rxPending.empty())
                {
                    if (!rxCv.wait_until(
                            lock, deadline, [&] { return !rxPending.empty(); }
                        ))
                    {
                        return pred();
                    }
                }
                chunk.swap(rxPending);
            }
            clockMs += 2U;
            vmxDeckClientProtoFeedBytes(
                &proto, chunk.data(), chunk.size(), clockMs
            );
        }
        return true;
    };

    ASSERT_TRUE(server.start());
    ASSERT_TRUE(pClientTransport->start());

    // Drive C11 CLIENT_HELLO across InMemoryTransport to C++20 ServerSession.
    vmxDeckClientProtoTick(&proto, 100U);

    ASSERT_TRUE(pumpUntil(
        [&]
        {
            return proto.linkState == VMXDECK_LINK_READY &&
                   state.deviceCount == 1U && state.sessionCount == 1U;
        }
    ));

    // Drive C11 input controller -> optimistic update + wire commands -> C++20
    // ServerSession -> FakeVmx backend + ACK back to C11 client.
    const vmxDeckInputEvent_t muteEv{
        .kind  = VMXDECK_INPUT_MUTE_PRESS,
        .delta = 0,
    };
    (void)vmxDeckClientAppHandleInput(&app, &proto, &muteEv, 200U);
    const vmxDeckInputEvent_t volEv{
        .kind  = VMXDECK_INPUT_VOL_DELTA,
        .delta = -2,
    };
    (void)vmxDeckClientAppHandleInput(&app, &proto, &volEv, 210U);

    ASSERT_TRUE(pumpUntil([&] { return proto.diag.acksOk >= 2U; }));

    EXPECT_TRUE(pDev->isMuted());
    EXPECT_LT(pDev->getVolume(), 0.70F);

    pClientTransport->stop();
    server.stop();
}
