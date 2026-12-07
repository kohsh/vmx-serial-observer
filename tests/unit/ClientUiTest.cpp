/**
 * @file ClientUiTest.cpp
 * @brief Unit tests for client_core strip-buffered 320x240 UI renderer.
 */

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vso/client_core/client_ui.h>
#include <vso/wire_protocol/codec.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstring>
#include <set>
#include <vector>

/* ==== Internal Types ====================================================== */

namespace
{

constexpr size_t kFramePixels =
    static_cast<size_t>(VSO_UI_WIDTH) * static_cast<size_t>(VSO_UI_HEIGHT);
constexpr size_t kStripPixels =
    static_cast<size_t>(VSO_UI_WIDTH) * static_cast<size_t>(VSO_UI_STRIP_H);

struct MockDisplay
{
    std::array<uint16_t, kFramePixels> fb{};
    uint32_t                           flushCount = 0U;
    std::vector<const uint16_t *>      seenBufs;

    static void flushFn(
        uint16_t        x0,
        uint16_t        y0,
        uint16_t        x1,
        uint16_t        y1,
        const uint16_t *pPixels,
        void           *pUd
    )
    {
        auto *pSelf = static_cast<MockDisplay *>(pUd);
        ASSERT_LT(x0, VSO_UI_WIDTH);
        ASSERT_LT(x1, VSO_UI_WIDTH);
        ASSERT_LE(x0, x1);
        ASSERT_LT(y0, VSO_UI_HEIGHT);
        ASSERT_LT(y1, VSO_UI_HEIGHT);
        ASSERT_LE(y0, y1);
        ASSERT_NE(pPixels, nullptr);

        const size_t w = static_cast<size_t>(x1) - static_cast<size_t>(x0) + 1U;
        const size_t h = static_cast<size_t>(y1) - static_cast<size_t>(y0) + 1U;
        for (size_t row = 0U; row < h; ++row)
        {
            std::memcpy(
                pSelf->fb.data() +
                    ((static_cast<size_t>(y0) + row) * VSO_UI_WIDTH) + x0,
                pPixels + (row * w), w * sizeof(uint16_t)
            );
        }
        pSelf->flushCount++;
        pSelf->seenBufs.push_back(pPixels);
    }

    [[nodiscard]] size_t uniqueColors() const
    {
        const std::set<uint16_t> colors(fb.begin(), fb.end());
        return colors.size();
    }
};

/* ==== Static Function Implementations ===================================== */

vsoClientState_t
makeSampleState()
{
    vsoClientState_t state{};
    vsoClientStateInit(&state);

    vsoMessage_t msg{};
    msg.header.version                = VSO_PROTOCOL_VERSION;
    msg.header.msgType                = VSO_MSG_DEVICE_ADDED;
    msg.body.deviceAdded.deviceHandle = 1U;
    msg.body.deviceAdded.state        = VSO_DEVICE_STATE_ACTIVE;
    msg.body.deviceAdded.bIsDefault   = 1U;
    msg.body.deviceAdded.volume       = vsoUq115FromPercent(75U);
    vsoCopyName(
        msg.body.deviceAdded.name, &msg.body.deviceAdded.nameLen, "Speakers", 8U
    );
    vsoClientStateApplyMessage(&state, &msg);

    std::memset(&msg, 0, sizeof(msg));
    msg.header.version                      = VSO_PROTOCOL_VERSION;
    msg.header.msgType                      = VSO_MSG_SESSION_ADDED;
    msg.body.sessionAdded.sessionHandle     = 10U;
    msg.body.sessionAdded.deviceHandle      = 1U;
    msg.body.sessionAdded.state             = VSO_SESSION_STATE_ACTIVE;
    msg.body.sessionAdded.controlCapability = VSO_CONTROL_FULL;
    msg.body.sessionAdded.volume            = vsoUq115FromPercent(60U);
    vsoCopyName(
        msg.body.sessionAdded.name, &msg.body.sessionAdded.nameLen, "Spotify",
        7U
    );
    vsoClientStateApplyMessage(&state, &msg);

    std::memset(&msg, 0, sizeof(msg));
    msg.header.version            = VSO_PROTOCOL_VERSION;
    msg.header.msgType            = VSO_MSG_PEAK_BATCH;
    msg.body.peakBatch.count      = 2U;
    msg.body.peakBatch.entries[0] = {
        .kind   = VSO_PEAK_TARGET_DEVICE,
        .handle = 1U,
        .peak   = vsoUq115FromPercent(82U),
    };
    msg.body.peakBatch.entries[1] = {
        .kind   = VSO_PEAK_TARGET_SESSION,
        .handle = 10U,
        .peak   = vsoUq115FromPercent(94U),
    };
    vsoClientStateApplyMessage(&state, &msg);

    return state;
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    ClientUiTest,
    AllFiveModesRenderDistinctFramesWithPingPongBuffers
)
{
    const auto state = makeSampleState();

    vsoClientApp_t app{};
    vsoClientAppInit(&app);

    vsoClientDiag_t diag{};
    diag.linkState          = VSO_LINK_READY;
    diag.sessionEpoch       = 3U;
    diag.activePeakPeriodMs = 50U;
    diag.lastRttMs          = 4U;
    diag.rxFrames           = 120U;
    diag.txFrames           = 45U;

    std::array<uint16_t, kStripPixels> bufA{};
    std::array<uint16_t, kStripPixels> bufB{};
    MockDisplay                        disp;

    const vsoUiTarget_t target{
        .pStripBufA = bufA.data(),
        .pStripBufB = bufB.data(),
        .pFlushFn   = &MockDisplay::flushFn,
        .pUserData  = &disp,
    };

    std::vector<std::array<uint16_t, kFramePixels>> frames;

    for (uint8_t m = 0U; m < static_cast<uint8_t>(VSO_APP_MODE_COUNT); ++m)
    {
        app.mode        = static_cast<vsoAppMode_t>(m);
        disp.flushCount = 0U;
        disp.seenBufs.clear();

        const uint8_t flushed =
            vsoUiRender(&target, &app, &state, &diag, VSO_UI_ALL_STRIPS_MASK);
        EXPECT_EQ(flushed, VSO_UI_STRIP_COUNT);
        EXPECT_EQ(disp.flushCount, VSO_UI_STRIP_COUNT);
        EXPECT_GE(disp.uniqueColors(), 4U);

        // Verify ping-pong alternation between bufA and bufB.
        ASSERT_EQ(disp.seenBufs.size(), VSO_UI_STRIP_COUNT);
        for (size_t i = 0U; i < disp.seenBufs.size(); ++i)
        {
            EXPECT_EQ(
                disp.seenBufs[i], (i % 2U == 0U) ? bufA.data() : bufB.data()
            );
        }

        frames.push_back(disp.fb);
    }

    // Every mode should render a visibly distinct framebuffer.
    for (size_t i = 0U; i < frames.size(); ++i)
    {
        for (size_t j = i + 1U; j < frames.size(); ++j)
        {
            EXPECT_NE(frames[i], frames[j])
                << "Mode " << i << " matched mode " << j;
        }
    }
}

TEST(
    ClientUiTest,
    DirtyBandCullingAndSleepBlackout
)
{
    const auto state = makeSampleState();

    vsoClientApp_t app{};
    vsoClientAppInit(&app);

    vsoClientDiag_t diag{};
    diag.linkState = VSO_LINK_READY;

    std::array<uint16_t, kStripPixels> bufA{};
    MockDisplay                        disp;
    const vsoUiTarget_t                target{
        .pStripBufA = bufA.data(),
        .pStripBufB = nullptr,
        .pFlushFn   = &MockDisplay::flushFn,
        .pUserData  = &disp,
    };

    // Focus VU peak dirty mask updates only 2 strips instead of all 10.
    app.mode            = VSO_APP_MODE_FOCUS_VU;
    const uint16_t mask = vsoUiPeakDirtyMask(app.mode);
    EXPECT_EQ(vsoUiRender(&target, &app, &state, &diag, mask), 2U);

    // Settings mode needs 0 peak strips.
    EXPECT_EQ(vsoUiPeakDirtyMask(VSO_APP_MODE_SETTINGS), 0U);

    // Sleep mode blacks out every single pixel.
    app.bDisplaySleeping = true;
    EXPECT_EQ(
        vsoUiRender(&target, &app, &state, &diag, VSO_UI_ALL_STRIPS_MASK),
        VSO_UI_STRIP_COUNT
    );
    const bool bAllBlack = std::ranges::all_of(
        disp.fb, [](uint16_t px) { return px == VSO_COL_BLACK; }
    );
    EXPECT_TRUE(bAllBlack);
}

TEST(
    ClientUiTest,
    WaitingOverlayAndDiagnosticsSystemPage
)
{
    vsoClientState_t emptyState{};
    vsoClientStateInit(&emptyState);

    vsoClientApp_t app{};
    vsoClientAppInit(&app);

    vsoClientDiag_t diag{};
    diag.linkState = VSO_LINK_DISCONNECTED;

    std::array<uint16_t, kStripPixels> bufA{};
    std::array<uint16_t, kStripPixels> bufB{};
    MockDisplay                        disp;
    const vsoUiTarget_t                target{
        .pStripBufA = bufA.data(),
        .pStripBufB = bufB.data(),
        .pFlushFn   = &MockDisplay::flushFn,
        .pUserData  = &disp,
    };

    // Disconnected empty state renders Waiting overlay (exercises
    // s_drawWaitingOverlay).
    EXPECT_EQ(
        vsoUiRender(&target, &app, &emptyState, &diag, VSO_UI_ALL_STRIPS_MASK),
        VSO_UI_STRIP_COUNT
    );
    EXPECT_GE(disp.uniqueColors(), 3U);

    // Handshaking empty state also renders cleanly.
    diag.linkState = VSO_LINK_HANDSHAKING;
    EXPECT_EQ(
        vsoUiRender(&target, &app, &emptyState, &diag, VSO_UI_ALL_STRIPS_MASK),
        VSO_UI_STRIP_COUNT
    );

    // Connected Diagnostics Mode: Link Page (scroll 0) vs System Page (scroll 1
    // -> s_drawDiagPageSystem).
    const auto sampleState   = makeSampleState();
    app.mode                 = VSO_APP_MODE_DIAGNOSTICS;
    diag.linkState           = VSO_LINK_READY;
    diag.rtosFreeHeapBytes   = 24576U;
    diag.rtosMinHeapBytes    = 16384U;
    diag.rtosProtoStackHwm   = 210U;
    diag.rtosInputStackHwm   = 140U;
    diag.rtosDisplayStackHwm = 260U;
    diag.pBoardName          = "BlackPill";

    app.diagScroll = 0U;
    EXPECT_EQ(
        vsoUiRender(&target, &app, &sampleState, &diag, VSO_UI_ALL_STRIPS_MASK),
        VSO_UI_STRIP_COUNT
    );
    const auto linkPageFb = disp.fb;

    app.diagScroll = 1U;
    EXPECT_EQ(
        vsoUiRender(&target, &app, &sampleState, &diag, VSO_UI_ALL_STRIPS_MASK),
        VSO_UI_STRIP_COUNT
    );
    const auto sysPageFb = disp.fb;

    EXPECT_NE(linkPageFb, sysPageFb);
    EXPECT_GE(disp.uniqueColors(), 4U);
}
