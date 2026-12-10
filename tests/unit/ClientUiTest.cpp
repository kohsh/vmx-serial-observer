/**
 * @file ClientUiTest.cpp
 * @brief Unit tests for the client_core strip-buffered UI renderer at the
 *        320x240 reference size and at other panel sizes.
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
#include <string>
#include <vector>

/* ==== Internal Types ====================================================== */

namespace
{

constexpr vsoUiDisplaySpec_t kRefSpec = {
    .width       = 320U,
    .height      = 240U,
    .stripHeight = 24U,
};
constexpr uint8_t kRefStripCount = 10U;
constexpr size_t  kRefStripPixels =
    static_cast<size_t>(kRefSpec.width) * kRefSpec.stripHeight;

/** Full-frame capture that checks every flush lies inside the panel. */
struct MockDisplay
{
    explicit MockDisplay(
        const vsoUiDisplaySpec_t &spec = kRefSpec
    )
    : width(spec.width), height(spec.height),
      fb(static_cast<size_t>(spec.width) * spec.height, 0U)
    {
    }

    uint16_t                      width;
    uint16_t                      height;
    std::vector<uint16_t>         fb;
    uint32_t                      flushCount = 0U;
    std::vector<const uint16_t *> seenBufs;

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
        ASSERT_LT(x0, pSelf->width);
        ASSERT_LT(x1, pSelf->width);
        ASSERT_LE(x0, x1);
        ASSERT_LT(y0, pSelf->height);
        ASSERT_LT(y1, pSelf->height);
        ASSERT_LE(y0, y1);
        ASSERT_NE(pPixels, nullptr);

        const size_t w = static_cast<size_t>(x1) - static_cast<size_t>(x0) + 1U;
        const size_t h = static_cast<size_t>(y1) - static_cast<size_t>(y0) + 1U;
        for (size_t row = 0U; row < h; ++row)
        {
            std::memcpy(
                pSelf->fb.data() +
                    ((static_cast<size_t>(y0) + row) * pSelf->width) + x0,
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

    [[nodiscard]] bool rowIsSolid(
        uint16_t y,
        uint16_t color
    ) const
    {
        const auto begin = fb.begin() + (static_cast<ptrdiff_t>(y) * width);
        return std::all_of(
            begin, begin + width, [color](uint16_t px) { return px == color; }
        );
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

/** One device with @p sessions sessions, all with live peaks. */
vsoClientState_t
makeManyItemsState
(
    uint8_t sessions,
    uint8_t peakPct
)
{
    vsoClientState_t state{};
    vsoClientStateInit(&state);

    vsoMessage_t msg{};
    msg.header.version                = VSO_PROTOCOL_VERSION;
    msg.header.msgType                = VSO_MSG_DEVICE_ADDED;
    msg.body.deviceAdded.deviceHandle = 1U;
    msg.body.deviceAdded.state        = VSO_DEVICE_STATE_ACTIVE;
    msg.body.deviceAdded.bIsDefault   = 1U;
    msg.body.deviceAdded.volume       = vsoUq115FromPercent(70U);
    vsoCopyName(
        msg.body.deviceAdded.name, &msg.body.deviceAdded.nameLen, "Speakers", 8U
    );
    vsoClientStateApplyMessage(&state, &msg);

    for (uint8_t i = 0U; i < sessions; ++i)
    {
        std::memset(&msg, 0, sizeof(msg));
        msg.header.version                  = VSO_PROTOCOL_VERSION;
        msg.header.msgType                  = VSO_MSG_SESSION_ADDED;
        msg.body.sessionAdded.sessionHandle = static_cast<uint16_t>(10U + i);
        msg.body.sessionAdded.deviceHandle  = 1U;
        msg.body.sessionAdded.state         = VSO_SESSION_STATE_ACTIVE;
        msg.body.sessionAdded.controlCapability = VSO_CONTROL_FULL;
        msg.body.sessionAdded.volume =
            vsoUq115FromPercent(static_cast<uint8_t>(20U + (i * 7U)));
        const std::string name = "App " + std::to_string(i);
        vsoCopyName(
            msg.body.sessionAdded.name, &msg.body.sessionAdded.nameLen,
            name.c_str(), name.size()
        );
        vsoClientStateApplyMessage(&state, &msg);
    }

    std::memset(&msg, 0, sizeof(msg));
    msg.header.version            = VSO_PROTOCOL_VERSION;
    msg.header.msgType            = VSO_MSG_PEAK_BATCH;
    msg.body.peakBatch.count      = 1U;
    msg.body.peakBatch.entries[0] = {
        .kind   = VSO_PEAK_TARGET_DEVICE,
        .handle = 1U,
        .peak   = vsoUq115FromPercent(peakPct),
    };
    vsoClientStateApplyMessage(&state, &msg);
    for (uint8_t i = 0U; i < sessions; ++i)
    {
        msg.body.peakBatch.entries[0] = {
            .kind   = VSO_PEAK_TARGET_SESSION,
            .handle = static_cast<uint16_t>(10U + i),
            .peak   = vsoUq115FromPercent(
                static_cast<uint8_t>((peakPct + (i * 11U)) % 100U)
            ),
        };
        vsoClientStateApplyMessage(&state, &msg);
    }
    return state;
}

/** Renders @p mask of a frame into @p pDisp with ping-pong buffers. */
uint8_t
renderInto
(
    MockDisplay              *pDisp,
    const vsoUiDisplaySpec_t &spec,
    const vsoClientApp_t     &app,
    const vsoClientState_t   &state,
    const vsoClientDiag_t    &diag,
    uint32_t                  mask
)
{
    const size_t stripPixels =
        static_cast<size_t>(spec.width) * spec.stripHeight;
    std::vector<uint16_t> bufA(stripPixels, 0U);
    std::vector<uint16_t> bufB(stripPixels, 0U);
    const vsoUiTarget_t   target{
        .display    = spec,
        .pStripBufA = bufA.data(),
        .pStripBufB = bufB.data(),
        .pFlushFn   = &MockDisplay::flushFn,
        .pUserData  = pDisp,
    };
    return vsoUiRender(&target, &app, &state, &diag, mask);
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

    std::array<uint16_t, kRefStripPixels> bufA{};
    std::array<uint16_t, kRefStripPixels> bufB{};
    MockDisplay                           disp;

    const vsoUiTarget_t target{
        .display    = kRefSpec,
        .pStripBufA = bufA.data(),
        .pStripBufB = bufB.data(),
        .pFlushFn   = &MockDisplay::flushFn,
        .pUserData  = &disp,
    };

    std::vector<std::vector<uint16_t>> frames;

    for (uint8_t m = 0U; m < static_cast<uint8_t>(VSO_APP_MODE_COUNT); ++m)
    {
        app.mode        = static_cast<vsoAppMode_t>(m);
        disp.flushCount = 0U;
        disp.seenBufs.clear();

        const uint8_t flushed = vsoUiRender(
            &target, &app, &state, &diag, vsoUiAllStripsMask(&kRefSpec)
        );
        EXPECT_EQ(flushed, kRefStripCount);
        EXPECT_EQ(disp.flushCount, kRefStripCount);
        EXPECT_GE(disp.uniqueColors(), 4U);

        // Verify ping-pong alternation between bufA and bufB.
        ASSERT_EQ(disp.seenBufs.size(), kRefStripCount);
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

    std::array<uint16_t, kRefStripPixels> bufA{};
    MockDisplay                           disp;
    const vsoUiTarget_t                   target{
        .display    = kRefSpec,
        .pStripBufA = bufA.data(),
        .pStripBufB = nullptr,
        .pFlushFn   = &MockDisplay::flushFn,
        .pUserData  = &disp,
    };

    // Focus VU peak dirty mask updates only 2 strips instead of all 10.
    app.mode            = VSO_APP_MODE_FOCUS_VU;
    const uint32_t mask = vsoUiPeakDirtyMask(app.mode, &kRefSpec);
    EXPECT_EQ(vsoUiRender(&target, &app, &state, &diag, mask), 2U);

    // Settings mode needs 0 peak strips.
    EXPECT_EQ(vsoUiPeakDirtyMask(VSO_APP_MODE_SETTINGS, &kRefSpec), 0U);

    // Sleep mode blacks out every single pixel.
    app.bDisplaySleeping = true;
    EXPECT_EQ(
        vsoUiRender(
            &target, &app, &state, &diag, vsoUiAllStripsMask(&kRefSpec)
        ),
        kRefStripCount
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

    std::array<uint16_t, kRefStripPixels> bufA{};
    std::array<uint16_t, kRefStripPixels> bufB{};
    MockDisplay                           disp;
    const vsoUiTarget_t                   target{
        .display    = kRefSpec,
        .pStripBufA = bufA.data(),
        .pStripBufB = bufB.data(),
        .pFlushFn   = &MockDisplay::flushFn,
        .pUserData  = &disp,
    };

    // Disconnected empty state renders Waiting overlay (exercises
    // s_drawWaitingOverlay).
    EXPECT_EQ(
        vsoUiRender(
            &target, &app, &emptyState, &diag, vsoUiAllStripsMask(&kRefSpec)
        ),
        kRefStripCount
    );
    EXPECT_GE(disp.uniqueColors(), 3U);

    // Handshaking empty state also renders cleanly.
    diag.linkState = VSO_LINK_HANDSHAKING;
    EXPECT_EQ(
        vsoUiRender(
            &target, &app, &emptyState, &diag, vsoUiAllStripsMask(&kRefSpec)
        ),
        kRefStripCount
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
        vsoUiRender(
            &target, &app, &sampleState, &diag, vsoUiAllStripsMask(&kRefSpec)
        ),
        kRefStripCount
    );
    const auto linkPageFb = disp.fb;

    app.diagScroll = 1U;
    EXPECT_EQ(
        vsoUiRender(
            &target, &app, &sampleState, &diag, vsoUiAllStripsMask(&kRefSpec)
        ),
        kRefStripCount
    );
    const auto sysPageFb = disp.fb;

    EXPECT_NE(linkPageFb, sysPageFb);
    EXPECT_GE(disp.uniqueColors(), 4U);
}

/* ==== Other Panel Sizes =================================================== */

namespace
{

class ClientUiReflowTest : public ::testing::TestWithParam<vsoUiDisplaySpec_t>
{
};

} // namespace

TEST_P(
    ClientUiReflowTest,
    EveryModeFillsThePanelWithoutSpillingIntoHeaderOrFooter
)
{
    const vsoUiDisplaySpec_t spec  = GetParam();
    const uint8_t            count = vsoUiStripCount(&spec);
    ASSERT_TRUE(vsoUiDisplaySpecIsValid(&spec));
    ASSERT_EQ(count, spec.height / spec.stripHeight);

    vsoClientState_t state = makeManyItemsState(14U, 60U);
    state.bHasSelection    = true;
    state.selectedIndex    = 3U;

    vsoClientApp_t app{};
    vsoClientAppInit(&app);
    vsoClientAppSetViewport(
        &app, vsoUiMixerListRows(&spec), vsoUiFaderBankColumns(&spec)
    );

    vsoClientDiag_t diag{};
    diag.linkState = VSO_LINK_READY;

    const auto headerBorderY = static_cast<uint16_t>(23U);
    const auto footerBorderY = static_cast<uint16_t>(spec.height - 24U);

    std::vector<std::vector<uint16_t>> frames;
    for (uint8_t m = 0U; m < static_cast<uint8_t>(VSO_APP_MODE_COUNT); ++m)
    {
        app.mode = static_cast<vsoAppMode_t>(m);
        MockDisplay disp(spec);
        EXPECT_EQ(
            renderInto(
                &disp, spec, app, state, diag, vsoUiAllStripsMask(&spec)
            ),
            count
        );
        EXPECT_EQ(disp.flushCount, count);
        EXPECT_TRUE(disp.rowIsSolid(headerBorderY, VSO_COL_BORDER))
            << "mode " << static_cast<int>(m);
        EXPECT_TRUE(disp.rowIsSolid(footerBorderY, VSO_COL_BORDER))
            << "mode " << static_cast<int>(m);
        EXPECT_GE(disp.uniqueColors(), 4U);
        frames.push_back(disp.fb);
    }
    for (size_t i = 0U; i < frames.size(); ++i)
    {
        for (size_t j = i + 1U; j < frames.size(); ++j)
        {
            EXPECT_NE(frames[i], frames[j])
                << "Mode " << i << " matched mode " << j;
        }
    }
}

TEST_P(
    ClientUiReflowTest,
    PeakOnlyRedrawMatchesAFullRedraw
)
{
    const vsoUiDisplaySpec_t spec = GetParam();

    const vsoClientState_t before = makeManyItemsState(14U, 20U);
    const vsoClientState_t after  = makeManyItemsState(14U, 85U);

    vsoClientApp_t app{};
    vsoClientAppInit(&app);
    vsoClientAppSetViewport(
        &app, vsoUiMixerListRows(&spec), vsoUiFaderBankColumns(&spec)
    );

    vsoClientDiag_t diag{};
    diag.linkState = VSO_LINK_READY;

    for (const vsoAppMode_t mode : {
             VSO_APP_MODE_MIXER_LIST,
             VSO_APP_MODE_FOCUS_VU,
             VSO_APP_MODE_FADER_BANK,
         })
    {
        app.mode            = mode;
        const uint32_t mask = vsoUiPeakDirtyMask(mode, &spec);
        EXPECT_NE(mask, 0U);
        // A subset of the panel; with coarse strips it may be all of it.
        EXPECT_EQ(mask & ~vsoUiAllStripsMask(&spec), 0U);

        // Peaks change, then only the peak strips are redrawn...
        MockDisplay partial(spec);
        (void)renderInto(
            &partial, spec, app, before, diag, vsoUiAllStripsMask(&spec)
        );
        (void)renderInto(&partial, spec, app, after, diag, mask);

        // ...which must give the same frame as redrawing everything.
        MockDisplay full(spec);
        (void)renderInto(
            &full, spec, app, after, diag, vsoUiAllStripsMask(&spec)
        );
        EXPECT_EQ(partial.fb, full.fb) << "mode " << static_cast<int>(mode);
    }
}

INSTANTIATE_TEST_SUITE_P(
    PanelSizes,
    ClientUiReflowTest,
    ::testing::Values(
        vsoUiDisplaySpec_t{.width = 320U, .height = 240U, .stripHeight = 24U},
        vsoUiDisplaySpec_t{.width = 240U, .height = 240U, .stripHeight = 24U},
        vsoUiDisplaySpec_t{.width = 240U, .height = 320U, .stripHeight = 40U},
        vsoUiDisplaySpec_t{.width = 480U, .height = 320U, .stripHeight = 32U},
        vsoUiDisplaySpec_t{.width = 480U, .height = 320U, .stripHeight = 20U},
        vsoUiDisplaySpec_t{.width = 320U, .height = 480U, .stripHeight = 16U},
        vsoUiDisplaySpec_t{.width = 800U, .height = 480U, .stripHeight = 15U}
    )
);

TEST(
    ClientUiTest,
    ViewportGrowsWithThePanel
)
{
    const auto rowsCols = [](uint16_t w, uint16_t h)
    {
        const vsoUiDisplaySpec_t spec{
            .width       = w,
            .height      = h,
            .stripHeight = 16U,
        };
        return std::pair<int, int>{vsoUiMixerListRows(&spec),
                                   vsoUiFaderBankColumns(&spec)};
    };
    EXPECT_EQ(rowsCols(320U, 240U), std::make_pair(5, 4));
    EXPECT_EQ(rowsCols(240U, 240U), std::make_pair(5, 3));
    EXPECT_EQ(rowsCols(480U, 320U), std::make_pair(7, 6));
    EXPECT_EQ(rowsCols(320U, 480U), std::make_pair(11, 4));
    EXPECT_EQ(rowsCols(800U, 480U), std::make_pair(11, 10));

    // The app's default viewport is the 320x240 reference layout.
    vsoClientApp_t app{};
    vsoClientAppInit(&app);
    EXPECT_EQ(app.listVisibleRows, vsoUiMixerListRows(&kRefSpec));
    EXPECT_EQ(app.faderVisibleCols, vsoUiFaderBankColumns(&kRefSpec));

    // Scrolling keeps the selection inside the configured window.
    vsoClientState_t state = makeManyItemsState(14U, 50U);
    state.bHasSelection    = true;
    state.selectedIndex    = 8U;
    vsoClientAppSetViewport(&app, 7U, 6U);
    vsoClientAppSyncScroll(&app, &state);
    EXPECT_EQ(app.listScrollTop, 2U);
    EXPECT_EQ(app.faderScrollLeft, 3U);

    // Zero leaves the viewport unchanged.
    vsoClientAppSetViewport(&app, 0U, 0U);
    EXPECT_EQ(app.listVisibleRows, 7U);
    EXPECT_EQ(app.faderVisibleCols, 6U);
}

TEST(
    ClientUiTest,
    RejectsUnsupportedPanelSpecs
)
{
    const auto check = [](uint16_t w, uint16_t h, uint16_t stripH)
    {
        const vsoUiDisplaySpec_t spec{
            .width       = w,
            .height      = h,
            .stripHeight = stripH,
        };
        return vsoUiDisplaySpecIsValid(&spec);
    };
    EXPECT_TRUE(check(320U, 240U, 24U));
    EXPECT_FALSE(check(200U, 240U, 24U));  // narrower than the layout
    EXPECT_FALSE(check(320U, 200U, 20U));  // shorter than the layout
    EXPECT_FALSE(check(320U, 240U, 0U));   // no strips
    EXPECT_FALSE(check(320U, 240U, 25U));  // strips don't tile the height
    EXPECT_FALSE(check(320U, 264U, 8U));   // 33 strips > 32-bit mask
    EXPECT_FALSE(check(2048U, 240U, 24U)); // wider than supported
    EXPECT_FALSE(vsoUiDisplaySpecIsValid(nullptr));

    // Exactly 32 strips uses every mask bit.
    const vsoUiDisplaySpec_t full32{
        .width       = 320U,
        .height      = 256U,
        .stripHeight = 8U,
    };
    EXPECT_EQ(vsoUiStripCount(&full32), 32U);
    EXPECT_EQ(vsoUiAllStripsMask(&full32), UINT32_MAX);

    // An invalid spec renders nothing and reports no strips or rows.
    const vsoUiDisplaySpec_t bad{
        .width       = 320U,
        .height      = 240U,
        .stripHeight = 25U,
    };
    EXPECT_EQ(vsoUiStripCount(&bad), 0U);
    EXPECT_EQ(vsoUiAllStripsMask(&bad), 0U);
    EXPECT_EQ(vsoUiMixerListRows(&bad), 0U);
    EXPECT_EQ(vsoUiFaderBankColumns(&bad), 0U);
    EXPECT_EQ(vsoUiPeakDirtyMask(VSO_APP_MODE_MIXER_LIST, &bad), 0U);

    const vsoClientState_t state = makeSampleState();
    vsoClientApp_t         app{};
    vsoClientAppInit(&app);
    const vsoClientDiag_t diag{};
    MockDisplay           disp;
    EXPECT_EQ(renderInto(&disp, bad, app, state, diag, UINT32_MAX), 0U);
    EXPECT_EQ(disp.flushCount, 0U);
}
