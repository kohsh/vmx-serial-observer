#include <vso/client_core/client_ui.h>
#include <vso/wire_protocol/codec.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <set>
#include <vector>

namespace
{

struct MockDisplay
{
    std::array<uint16_t, VSO_UI_WIDTH * VSO_UI_HEIGHT> fb{};
    uint32_t                                           flush_count = 0;
    std::vector<const uint16_t *>                      seen_bufs;

    static void flushFn(
        uint16_t        x0,
        uint16_t        y0,
        uint16_t        x1,
        uint16_t        y1,
        const uint16_t *pixels,
        void           *ud)
    {
        auto *self = static_cast<MockDisplay *>(ud);
        ASSERT_LT(x0, VSO_UI_WIDTH);
        ASSERT_LT(x1, VSO_UI_WIDTH);
        ASSERT_LE(x0, x1);
        ASSERT_LT(y0, VSO_UI_HEIGHT);
        ASSERT_LT(y1, VSO_UI_HEIGHT);
        ASSERT_LE(y0, y1);
        ASSERT_NE(pixels, nullptr);

        size_t w = static_cast<size_t>(x1 - x0 + 1u);
        size_t h = static_cast<size_t>(y1 - y0 + 1u);
        for (size_t row = 0; row < h; ++row)
        {
            std::memcpy(
                self->fb.data() + (static_cast<size_t>(y0) + row) * VSO_UI_WIDTH + x0,
                pixels + row * w,
                w * sizeof(uint16_t));
        }
        self->flush_count++;
        self->seen_bufs.push_back(pixels);
    }

    size_t uniqueColors() const
    {
        std::set<uint16_t> colors(fb.begin(), fb.end());
        return colors.size();
    }
};

vso_client_state_t makeSampleState()
{
    vso_client_state_t state;
    vso_client_state_init(&state);

    vso_message_t msg{};
    msg.header.version  = VSO_PROTOCOL_VERSION;
    msg.header.msg_type = VSO_MSG_DEVICE_ADDED;
    msg.body.device_added.device_handle = 1u;
    msg.body.device_added.state         = VSO_DEVICE_STATE_ACTIVE;
    msg.body.device_added.is_default    = 1u;
    msg.body.device_added.volume        = vso_uq1_15_from_percent(75u);
    vso_copy_name(msg.body.device_added.name, &msg.body.device_added.name_len, "Speakers", 8u);
    vso_client_state_apply_message(&state, &msg);

    std::memset(&msg, 0, sizeof(msg));
    msg.header.version                   = VSO_PROTOCOL_VERSION;
    msg.header.msg_type                  = VSO_MSG_SESSION_ADDED;
    msg.body.session_added.session_handle = 10u;
    msg.body.session_added.device_handle  = 1u;
    msg.body.session_added.state          = VSO_SESSION_STATE_ACTIVE;
    msg.body.session_added.control_capability = VSO_CONTROL_FULL;
    msg.body.session_added.volume         = vso_uq1_15_from_percent(60u);
    vso_copy_name(msg.body.session_added.name, &msg.body.session_added.name_len, "Spotify", 7u);
    vso_client_state_apply_message(&state, &msg);

    std::memset(&msg, 0, sizeof(msg));
    msg.header.version               = VSO_PROTOCOL_VERSION;
    msg.header.msg_type              = VSO_MSG_PEAK_BATCH;
    msg.body.peak_batch.count        = 2u;
    msg.body.peak_batch.entries[0]   = { VSO_PEAK_TARGET_DEVICE, 1u, vso_uq1_15_from_percent(82u) };
    msg.body.peak_batch.entries[1]   = { VSO_PEAK_TARGET_SESSION, 10u, vso_uq1_15_from_percent(94u) };
    vso_client_state_apply_message(&state, &msg);

    return state;
}

TEST(ClientUiTest, AllFiveModesRenderDistinctFramesWithPingPongBuffers)
{
    auto state = makeSampleState();

    vso_client_app_t app;
    vso_client_app_init(&app);

    vso_client_diag_t diag{};
    diag.link_state            = VSO_LINK_READY;
    diag.session_epoch         = 3u;
    diag.active_peak_period_ms = 50u;
    diag.last_rtt_ms           = 4u;
    diag.rx_frames             = 120u;
    diag.tx_frames             = 45u;

    std::array<uint16_t, VSO_UI_STRIP_PIXELS> buf_a{};
    std::array<uint16_t, VSO_UI_STRIP_PIXELS> buf_b{};
    MockDisplay disp;

    vso_ui_target_t target{ buf_a.data(), buf_b.data(), &MockDisplay::flushFn, &disp };

    std::vector<std::array<uint16_t, VSO_UI_WIDTH * VSO_UI_HEIGHT>> frames;

    for (uint8_t m = 0u; m < static_cast<uint8_t>(VSO_APP_MODE_COUNT); ++m)
    {
        app.mode = static_cast<vso_app_mode_t>(m);
        disp.flush_count = 0u;
        disp.seen_bufs.clear();

        uint8_t flushed = vso_ui_render(&target, &app, &state, &diag, VSO_UI_ALL_STRIPS_MASK);
        EXPECT_EQ(flushed, VSO_UI_STRIP_COUNT);
        EXPECT_EQ(disp.flush_count, VSO_UI_STRIP_COUNT);
        EXPECT_GE(disp.uniqueColors(), 4u);

        /* Verify ping-pong alternation between buf_a and buf_b. */
        ASSERT_EQ(disp.seen_bufs.size(), VSO_UI_STRIP_COUNT);
        for (size_t i = 0; i < disp.seen_bufs.size(); ++i)
        {
            EXPECT_EQ(disp.seen_bufs[i], (i % 2 == 0) ? buf_a.data() : buf_b.data());
        }

        frames.push_back(disp.fb);
    }

    /* Every mode should render a visibly distinct framebuffer. */
    for (size_t i = 0; i < frames.size(); ++i)
    {
        for (size_t j = i + 1; j < frames.size(); ++j)
        {
            EXPECT_NE(frames[i], frames[j]) << "Mode " << i << " matched mode " << j;
        }
    }
}

TEST(ClientUiTest, DirtyBandCullingAndSleepBlackout)
{
    auto state = makeSampleState();

    vso_client_app_t app;
    vso_client_app_init(&app);

    vso_client_diag_t diag{};
    diag.link_state = VSO_LINK_READY;

    std::array<uint16_t, VSO_UI_STRIP_PIXELS> buf_a{};
    MockDisplay disp;
    vso_ui_target_t target{ buf_a.data(), nullptr, &MockDisplay::flushFn, &disp };

    /* Focus VU peak dirty mask updates only 2 strips instead of all 10. */
    app.mode = VSO_APP_MODE_FOCUS_VU;
    uint16_t mask = vso_ui_peak_dirty_mask(app.mode);
    EXPECT_EQ(vso_ui_render(&target, &app, &state, &diag, mask), 2u);

    /* Settings mode needs 0 peak strips. */
    EXPECT_EQ(vso_ui_peak_dirty_mask(VSO_APP_MODE_SETTINGS), 0u);

    /* Sleep mode blacks out every single pixel. */
    app.display_sleeping = true;
    EXPECT_EQ(vso_ui_render(&target, &app, &state, &diag, VSO_UI_ALL_STRIPS_MASK), VSO_UI_STRIP_COUNT);
    bool all_black = std::all_of(disp.fb.begin(), disp.fb.end(), [](uint16_t px) {
        return px == VSO_COL_BLACK;
    });
    EXPECT_TRUE(all_black);
}

} // namespace
