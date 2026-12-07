/**
 * @file client_ui.c
 * @brief Lean C11 320x240 landscape UI renderer for all 5 VMX Serial Observer modes.
 */
#include <vso/client_core/client_ui.h>

#include <stdio.h>
#include <string.h>

/* ==== Formatting Helpers (No float printf needed on STM32) =============== */

static void format_percent(char *buf, size_t cap, uint8_t pct)
{
    (void)snprintf(buf, cap, "%3u%%", (unsigned)pct);
}

static const char *link_state_short(vso_client_link_state_t st)
{
    switch (st)
    {
        case VSO_LINK_READY:        return "SYNCED";
        case VSO_LINK_SYNCING:      return "SYNC..";
        case VSO_LINK_HANDSHAKING:  return "HELLO";
        case VSO_LINK_DISCONNECTED:
        default:                    return "OFFLINE";
    }
}

static uint16_t link_state_bg(vso_client_link_state_t st)
{
    switch (st)
    {
        case VSO_LINK_READY:       return VSO_COL_GREEN_DARK;
        case VSO_LINK_SYNCING:
        case VSO_LINK_HANDSHAKING: return VSO_RGB565(120, 68, 8);
        default:                   return VSO_COL_RED_DARK;
    }
}

static uint16_t link_state_fg(vso_client_link_state_t st)
{
    switch (st)
    {
        case VSO_LINK_READY:       return VSO_COL_GREEN;
        case VSO_LINK_SYNCING:
        case VSO_LINK_HANDSHAKING: return VSO_COL_AMBER;
        default:                   return VSO_COL_RED;
    }
}

/* ==== Common Chrome (Header Strip 0 & Footer Strip 9) ==================== */

static void draw_header(
    vso_gfx_t               *g,
    const vso_client_app_t  *app,
    const vso_client_diag_t *diag)
{
    vso_gfx_fill_rect(g, 0, 0, (int32_t)VSO_UI_WIDTH, 23, VSO_COL_HEADER);
    vso_gfx_fill_rect(g, 0, 23, (int32_t)VSO_UI_WIDTH, 1, VSO_COL_BORDER);

    vso_gfx_draw_text(g, 8, 5, "VMX", 3u, VSO_COL_CYAN, 2u);

    /* Mode pill. */
    vso_gfx_fill_round_rect(g, 54, 4, 86, 16, VSO_COL_CARD);
    vso_gfx_draw_rect(g, 54, 4, 86, 16, VSO_COL_CYAN);
    vso_gfx_draw_text(g, 60, 8, vso_app_mode_name(app->mode), 12u, VSO_COL_TEXT, 1u);

    /* Mode index badge (e.g., 1/5). */
    char idx_buf[8];
    (void)snprintf(idx_buf, sizeof(idx_buf), "%u/%u", (unsigned)app->mode + 1u, (unsigned)VSO_APP_MODE_COUNT);
    vso_gfx_draw_text(g, 148, 8, idx_buf, 4u, VSO_COL_TEXT_DIM, 1u);

    /* Right-aligned link status pill. */
    vso_client_link_state_t ls = (diag != NULL) ? diag->link_state : VSO_LINK_DISCONNECTED;
    vso_gfx_fill_round_rect(g, 254, 4, 58, 16, link_state_bg(ls));
    vso_gfx_draw_text(g, 262, 8, link_state_short(ls), 7u, link_state_fg(ls), 1u);
}

static void draw_footer(vso_gfx_t *g, vso_app_mode_t mode)
{
    vso_gfx_fill_rect(g, 0, 216, (int32_t)VSO_UI_WIDTH, 1, VSO_COL_BORDER);
    vso_gfx_fill_rect(g, 0, 217, (int32_t)VSO_UI_WIDTH, 23, VSO_COL_HEADER);

    const char *hint = "K1:SEL/MODE   K2:VOL/MUTE   HOLD K1:SLEEP";
    if (mode == VSO_APP_MODE_SETTINGS)
    {
        hint = "K1:ROW/MODE   K2:ADJUST/APPLY";
    }
    else if (mode == VSO_APP_MODE_DIAGNOSTICS)
    {
        hint = "K1:PAGE/MODE  K2:PING";
    }
    vso_gfx_draw_text(g, 8, 224, hint, 50u, VSO_COL_TEXT_DIM, 1u);
}

static void draw_waiting_overlay(vso_gfx_t *g, const vso_client_diag_t *diag)
{
    vso_gfx_fill_round_rect(g, 24, 64, 272, 112, VSO_COL_CARD);
    vso_gfx_draw_rect(g, 24, 64, 272, 112, VSO_COL_BORDER);

    vso_gfx_draw_text(g, 42, 82, "WAITING FOR HOST", 20u, VSO_COL_CYAN, 2u);

    vso_client_link_state_t ls = (diag != NULL) ? diag->link_state : VSO_LINK_DISCONNECTED;
    char status_line[40];
    (void)snprintf(
        status_line,
        sizeof(status_line),
        "Link: %s  (USB-C / UART)",
        link_state_short(ls));
    vso_gfx_draw_text(g, 42, 116, status_line, 38u, VSO_COL_TEXT, 1u);
    vso_gfx_draw_text(g, 42, 134, "Sending CLIENT_HELLO every 1.0s...", 38u, VSO_COL_TEXT_DIM, 1u);
    vso_gfx_draw_text(g, 42, 154, "Push K1 for Settings or Diagnostics", 38u, VSO_COL_AMBER, 1u);
}

/* ==== Mode 1: Mixer List ================================================= */

static void draw_mode_mixer_list(
    vso_gfx_t                *g,
    const vso_client_app_t   *app,
    const vso_client_state_t *state)
{
    if (state->item_count == 0u)
    {
        vso_gfx_draw_text(g, 64, 110, "No audio endpoints yet", 32u, VSO_COL_TEXT_DIM, 1u);
        return;
    }

    const uint8_t visible = 5u;
    for (uint8_t row = 0u; row < visible; ++row)
    {
        uint8_t idx = (uint8_t)(app->list_scroll_top + row);
        if (idx >= state->item_count)
        {
            break;
        }

        const vso_client_item_ref_t *ref = &state->items[idx];
        bool selected = state->has_selection && (idx == state->selected_index);

        const char  *name     = "";
        vso_uq1_15_t volume   = 0u;
        vso_uq1_15_t peak     = 0u;
        vso_uq1_15_t peak_h   = 0u;
        bool         muted    = false;
        bool         readonly = false;
        bool         is_def   = false;

        if (ref->is_device)
        {
            const vso_client_device_t *dev = &state->devices[ref->slot];
            name   = dev->name;
            volume = dev->volume;
            peak   = dev->peak;
            peak_h = dev->peak_hold;
            muted  = (dev->is_muted != 0u);
            is_def = (dev->is_default != 0u);
        }
        else
        {
            const vso_client_session_t *sess = &state->sessions[ref->slot];
            name     = sess->name;
            volume   = sess->volume;
            peak     = sess->peak;
            peak_h   = sess->peak_hold;
            muted    = (sess->is_muted != 0u);
            readonly = (sess->control_capability == (uint8_t)VSO_CONTROL_UNSUPPORTED);
        }

        int32_t ry = 28 + (int32_t)row * 37;
        vso_gfx_fill_round_rect(g, 6, ry, 302, 34, selected ? VSO_COL_CARD_SEL : VSO_COL_CARD);
        vso_gfx_draw_rect(g, 6, ry, 302, 34, selected ? VSO_COL_CYAN : VSO_COL_BORDER);

        /* Left tag pill: [D*] / [D] / [S]. */
        const char *tag = ref->is_device ? (is_def ? "D*" : "D ") : "S ";
        uint16_t tag_col = ref->is_device ? VSO_COL_CYAN : VSO_COL_INDIGO;
        vso_gfx_draw_text(g, 12, ry + 5, tag, 2u, tag_col, 1u);

        /* Name. */
        vso_gfx_draw_text(g, 30, ry + 5, name, 34u, selected ? VSO_COL_WHITE : VSO_COL_TEXT, 1u);

        /* Right-aligned percentage or MUTE / RO indicator. */
        if (readonly)
        {
            vso_gfx_draw_text(g, 272, ry + 5, "READ", 4u, VSO_COL_TEXT_DIM, 1u);
        }
        else if (muted)
        {
            vso_gfx_draw_text(g, 272, ry + 5, "MUTE", 4u, VSO_COL_RED, 1u);
        }
        else
        {
            char pct[8];
            format_percent(pct, sizeof(pct), vso_uq1_15_to_percent(volume));
            vso_gfx_draw_text(g, 272, ry + 5, pct, 4u, VSO_COL_TEXT, 1u);
        }

        /* Volume bar (286 px wide). */
        int32_t bar_x = 12;
        int32_t bar_w = 288;
        int32_t vol_w = (int32_t)(((uint32_t)vso_uq1_15_clamp(volume) * (uint32_t)bar_w) / VSO_UQ1_15_ONE);
        uint16_t bar_col = muted ? VSO_COL_RED : (ref->is_device ? VSO_COL_CYAN : VSO_COL_INDIGO);
        vso_gfx_fill_rect(g, bar_x, ry + 16, bar_w, 7, VSO_COL_TRACK);
        if (vol_w > 0)
        {
            vso_gfx_fill_rect(g, bar_x, ry + 16, vol_w, 7, bar_col);
        }

        /* Live peak meter directly beneath volume bar. */
        vso_gfx_draw_vu_bar_h(g, bar_x, ry + 25, bar_w, 5, peak, peak_h, VSO_COL_TRACK);
    }

    /* Scrollbar when item_count > visible. */
    if (state->item_count > visible)
    {
        int32_t track_y = 28;
        int32_t track_h = 182;
        vso_gfx_fill_rect(g, 312, track_y, 4, track_h, VSO_COL_TRACK);
        int32_t thumb_h = (track_h * (int32_t)visible) / (int32_t)state->item_count;
        if (thumb_h < 14)
        {
            thumb_h = 14;
        }
        int32_t max_scroll = (int32_t)(state->item_count - visible);
        int32_t thumb_y = track_y + ((track_h - thumb_h) * (int32_t)app->list_scroll_top) / max_scroll;
        vso_gfx_fill_rect(g, 312, thumb_y, 4, thumb_h, VSO_COL_CYAN);
    }
}

/* ==== Mode 2: Focus / Big VU ============================================= */

static void draw_mode_focus_vu(vso_gfx_t *g, const vso_client_state_t *state)
{
    vso_client_item_ref_t ref;
    if (!vso_client_state_get_selected(state, &ref))
    {
        vso_gfx_draw_text(g, 80, 110, "No item selected", 24u, VSO_COL_TEXT_DIM, 1u);
        return;
    }

    const char  *name     = "";
    const char  *subtitle = "";
    vso_uq1_15_t volume   = 0u;
    vso_uq1_15_t peak     = 0u;
    vso_uq1_15_t peak_h   = 0u;
    bool         muted    = false;
    bool         readonly = false;
    uint16_t     accent   = VSO_COL_CYAN;

    if (ref.is_device)
    {
        const vso_client_device_t *dev = &state->devices[ref.slot];
        name     = dev->name;
        subtitle = (dev->is_default != 0u) ? "DEFAULT OUTPUT DEVICE" : "AUDIO OUTPUT DEVICE";
        volume   = dev->volume;
        peak     = dev->peak;
        peak_h   = dev->peak_hold;
        muted    = (dev->is_muted != 0u);
    }
    else
    {
        const vso_client_session_t *sess = &state->sessions[ref.slot];
        name     = sess->name;
        readonly = (sess->control_capability == (uint8_t)VSO_CONTROL_UNSUPPORTED);
        subtitle = readonly ? "AUDIO SESSION (READ-ONLY)" : "AUDIO SESSION";
        volume   = sess->volume;
        peak     = sess->peak;
        peak_h   = sess->peak_hold;
        muted    = (sess->is_muted != 0u);
        accent   = VSO_COL_INDIGO;
    }

    vso_gfx_fill_round_rect(g, 10, 30, 300, 180, VSO_COL_CARD);
    vso_gfx_draw_rect(g, 10, 30, 300, 180, muted ? VSO_COL_RED : accent);

    vso_gfx_draw_text(g, 20, 38, subtitle, 34u, accent, 1u);
    vso_gfx_draw_text(g, 20, 52, name, 22u, VSO_COL_WHITE, 2u);

    /* Giant volume readout. */
    char pct[8];
    format_percent(pct, sizeof(pct), vso_uq1_15_to_percent(volume));
    vso_gfx_draw_text(g, 20, 78, pct, 4u, muted ? VSO_COL_TEXT_DIM : VSO_COL_WHITE, 3u);

    if (muted)
    {
        vso_gfx_fill_round_rect(g, 198, 78, 100, 24, VSO_COL_RED_DARK);
        vso_gfx_draw_rect(g, 198, 78, 100, 24, VSO_COL_RED);
        vso_gfx_draw_text(g, 218, 83, "MUTED", 5u, VSO_COL_RED, 2u);
    }
    else if (readonly)
    {
        vso_gfx_fill_round_rect(g, 192, 78, 106, 24, VSO_COL_TRACK);
        vso_gfx_draw_rect(g, 192, 78, 106, 24, VSO_COL_BORDER);
        vso_gfx_draw_text(g, 204, 86, "READ-ONLY", 9u, VSO_COL_TEXT_DIM, 1u);
    }

    /* Thick volume bar. */
    vso_gfx_draw_text(g, 20, 112, "VOLUME", 6u, VSO_COL_TEXT_DIM, 1u);
    int32_t bar_w = 280;
    int32_t vol_w = (int32_t)(((uint32_t)vso_uq1_15_clamp(volume) * (uint32_t)bar_w) / VSO_UQ1_15_ONE);
    vso_gfx_fill_rect(g, 20, 123, bar_w, 18, VSO_COL_TRACK);
    if (vol_w > 0)
    {
        vso_gfx_fill_rect(g, 20, 123, vol_w, 18, muted ? VSO_COL_RED : accent);
    }
    vso_gfx_draw_rect(g, 20, 123, bar_w, 18, VSO_COL_BORDER);

    /* Wide high-resolution live VU meter. */
    vso_gfx_draw_text(g, 20, 149, "PEAK METER", 10u, VSO_COL_TEXT_DIM, 1u);
    vso_gfx_draw_vu_bar_h(g, 20, 160, bar_w, 26, peak, peak_h, VSO_COL_TRACK);
    vso_gfx_draw_rect(g, 20, 160, bar_w, 26, VSO_COL_BORDER);

    /* Scale markings. */
    vso_gfx_draw_text(g, 20,  192, "-inf", 4u, VSO_COL_TEXT_DIM, 1u);
    vso_gfx_draw_text(g, 110, 192, "-12dB", 5u, VSO_COL_TEXT_DIM, 1u);
    vso_gfx_draw_text(g, 204, 192, "-6dB", 4u, VSO_COL_AMBER, 1u);
    vso_gfx_draw_text(g, 276, 192, "0dB", 3u, VSO_COL_RED, 1u);
}

/* ==== Mode 3: Console Fader Bank ========================================= */

static void draw_mode_fader_bank(
    vso_gfx_t                *g,
    const vso_client_app_t   *app,
    const vso_client_state_t *state)
{
    if (state->item_count == 0u)
    {
        vso_gfx_draw_text(g, 64, 110, "No audio channels yet", 32u, VSO_COL_TEXT_DIM, 1u);
        return;
    }

    const uint8_t cols = 4u;
    for (uint8_t c = 0u; c < cols; ++c)
    {
        uint8_t idx = (uint8_t)(app->fader_scroll_left + c);
        if (idx >= state->item_count)
        {
            break;
        }

        const vso_client_item_ref_t *ref = &state->items[idx];
        bool selected = state->has_selection && (idx == state->selected_index);

        const char  *name   = "";
        vso_uq1_15_t volume = 0u;
        vso_uq1_15_t peak   = 0u;
        vso_uq1_15_t peak_h = 0u;
        bool         muted  = false;

        if (ref->is_device)
        {
            const vso_client_device_t *dev = &state->devices[ref->slot];
            name   = dev->name;
            volume = dev->volume;
            peak   = dev->peak;
            peak_h = dev->peak_hold;
            muted  = (dev->is_muted != 0u);
        }
        else
        {
            const vso_client_session_t *sess = &state->sessions[ref->slot];
            name   = sess->name;
            volume = sess->volume;
            peak   = sess->peak;
            peak_h = sess->peak_hold;
            muted  = (sess->is_muted != 0u);
        }

        int32_t cx = 8 + (int32_t)c * 78;
        vso_gfx_fill_round_rect(g, cx, 28, 72, 184, selected ? VSO_COL_CARD_SEL : VSO_COL_CARD);
        vso_gfx_draw_rect(g, cx, 28, 72, 184, selected ? VSO_COL_CYAN : VSO_COL_BORDER);

        /* Top value / mute lamp. */
        if (muted)
        {
            vso_gfx_fill_rect(g, cx + 10, 33, 52, 13, VSO_COL_RED_DARK);
            vso_gfx_draw_text(g, cx + 22, 36, "MUTE", 4u, VSO_COL_RED, 1u);
        }
        else
        {
            char pct[8];
            format_percent(pct, sizeof(pct), vso_uq1_15_to_percent(volume));
            vso_gfx_draw_text(g, cx + 22, 36, pct, 4u, VSO_COL_TEXT, 1u);
        }

        /* Vertical volume fader track (left) + VU meter (right). */
        int32_t trk_y = 52;
        int32_t trk_h = 124;
        int32_t fill_h = (int32_t)(((uint32_t)vso_uq1_15_clamp(volume) * (uint32_t)trk_h) / VSO_UQ1_15_ONE);
        uint16_t fill_col = muted ? VSO_COL_RED : (ref->is_device ? VSO_COL_CYAN : VSO_COL_INDIGO);

        vso_gfx_fill_rect(g, cx + 14, trk_y, 20, trk_h, VSO_COL_TRACK);
        if (fill_h > 0)
        {
            vso_gfx_fill_rect(g, cx + 14, trk_y + trk_h - fill_h, 20, fill_h, fill_col);
        }
        /* Fader cap thumb. */
        int32_t thumb_y = trk_y + trk_h - fill_h - 3;
        if (thumb_y < trk_y)
        {
            thumb_y = trk_y;
        }
        if (thumb_y > trk_y + trk_h - 6)
        {
            thumb_y = trk_y + trk_h - 6;
        }
        vso_gfx_fill_rect(g, cx + 11, thumb_y, 26, 6, VSO_COL_WHITE);

        /* Vertical peak meter. */
        vso_gfx_draw_vu_bar_v(g, cx + 44, trk_y, 14, trk_h, peak, peak_h, VSO_COL_TRACK);

        /* Channel tag & short label at bottom. */
        vso_gfx_draw_text(g, cx + 6, 184, ref->is_device ? "DEV" : "APP", 3u,
                          ref->is_device ? VSO_COL_CYAN : VSO_COL_INDIGO, 1u);
        vso_gfx_draw_text(g, cx + 6, 196, name, 10u, VSO_COL_TEXT, 1u);
    }
}

/* ==== Mode 4: Settings =================================================== */

static void draw_mode_settings(vso_gfx_t *g, const vso_client_app_t *app)
{
    static const char *const kLabels[VSO_SETTING_COUNT] = {
        "Peak Meter Rate",
        "Volume Step Size",
        "LCD Backlight PWM",
        "Resync Host State"
    };

    char val_buf[24];
    for (uint8_t i = 0u; i < (uint8_t)VSO_SETTING_COUNT; ++i)
    {
        bool selected = (app->settings_cursor == i);
        int32_t ry = 32 + (int32_t)i * 44;

        vso_gfx_fill_round_rect(g, 12, ry, 296, 38, selected ? VSO_COL_CARD_SEL : VSO_COL_CARD);
        vso_gfx_draw_rect(g, 12, ry, 296, 38, selected ? VSO_COL_CYAN : VSO_COL_BORDER);

        vso_gfx_draw_text(g, 22, ry + 15, kLabels[i], 22u, selected ? VSO_COL_WHITE : VSO_COL_TEXT, 1u);

        switch ((vso_setting_item_t)i)
        {
            case VSO_SETTING_PEAK_RATE:
            {
                uint16_t p = vso_client_app_peak_period_ms(app);
                if (p == 0u)
                {
                    (void)snprintf(val_buf, sizeof(val_buf), "<  OFF  >");
                }
                else
                {
                    (void)snprintf(val_buf, sizeof(val_buf), "< %3u ms >", (unsigned)p);
                }
                vso_gfx_draw_text(g, 214, ry + 15, val_buf, 14u, VSO_COL_CYAN, 1u);
                break;
            }
            case VSO_SETTING_VOL_STEP:
                (void)snprintf(val_buf, sizeof(val_buf), "<  %u%%  >", (unsigned)vso_client_app_vol_step_pct(app));
                vso_gfx_draw_text(g, 226, ry + 15, val_buf, 12u, VSO_COL_CYAN, 1u);
                break;

            case VSO_SETTING_BACKLIGHT:
            {
                uint8_t bl = app->settings.backlight_pct;
                int32_t bw = (int32_t)(((uint32_t)bl * 64u) / 100u);
                vso_gfx_fill_rect(g, 166, ry + 14, 64, 10, VSO_COL_TRACK);
                vso_gfx_fill_rect(g, 166, ry + 14, bw, 10, VSO_COL_AMBER);
                (void)snprintf(val_buf, sizeof(val_buf), "%3u%%", (unsigned)bl);
                vso_gfx_draw_text(g, 240, ry + 15, val_buf, 6u, VSO_COL_AMBER, 1u);
                break;
            }

            case VSO_SETTING_RESYNC:
                vso_gfx_draw_text(g, 196, ry + 15, "[PUSH K2 SYNC]", 16u, VSO_COL_GREEN, 1u);
                break;

            default:
                break;
        }
    }
}

/* ==== Mode 5: Link Diagnostics =========================================== */

static void draw_diag_row(vso_gfx_t *g, int32_t row, const char *key, const char *val, uint16_t val_col)
{
    int32_t y = 36 + row * 21;
    vso_gfx_draw_text(g, 20,  y, key, 20u, VSO_COL_TEXT_DIM, 1u);
    vso_gfx_draw_text(g, 152, y, val, 24u, val_col, 1u);
}

static void draw_mode_diagnostics(
    vso_gfx_t                *g,
    const vso_client_app_t   *app,
    const vso_client_state_t *state,
    const vso_client_diag_t  *diag)
{
    vso_gfx_fill_round_rect(g, 10, 28, 300, 182, VSO_COL_CARD);
    vso_gfx_draw_rect(g, 10, 28, 300, 182, VSO_COL_BORDER);

    char buf[32];
    if (app->diag_scroll == 0u)
    {
        draw_diag_row(g, 0, "LINK STATE", link_state_short(diag->link_state), link_state_fg(diag->link_state));
        (void)snprintf(buf, sizeof(buf), "#%lu", (unsigned long)diag->session_epoch);
        draw_diag_row(g, 1, "SESSION EPOCH", buf, VSO_COL_TEXT);

        (void)snprintf(buf, sizeof(buf), "%u ms", (unsigned)diag->active_peak_period_ms);
        draw_diag_row(g, 2, "PEAK PERIOD", buf, VSO_COL_CYAN);

        (void)snprintf(buf, sizeof(buf), "%lu ms", (unsigned long)diag->last_rtt_ms);
        draw_diag_row(g, 3, "PING RTT", buf, VSO_COL_GREEN);

        (void)snprintf(buf, sizeof(buf), "%lu / %lu",
                       (unsigned long)diag->rx_frames, (unsigned long)diag->tx_frames);
        draw_diag_row(g, 4, "RX / TX FRAMES", buf, VSO_COL_TEXT);

        uint32_t wire_errs = diag->rx_crc_errors + diag->rx_cobs_errors +
                             diag->rx_length_errors + diag->rx_overflow_errors + diag->rx_decode_errors;
        (void)snprintf(buf, sizeof(buf), "%lu (CRC:%lu)",
                       (unsigned long)wire_errs, (unsigned long)diag->rx_crc_errors);
        draw_diag_row(g, 5, "WIRE ERRORS", buf, (wire_errs == 0u) ? VSO_COL_GREEN : VSO_COL_RED);

        (void)snprintf(buf, sizeof(buf), "%lu / %lu",
                       (unsigned long)diag->acks_ok, (unsigned long)diag->nacks);
        draw_diag_row(g, 6, "ACKS / NACKS", buf, (diag->nacks == 0u) ? VSO_COL_TEXT : VSO_COL_AMBER);

        (void)snprintf(buf, sizeof(buf), "%lu   [PAGE 1/2]", (unsigned long)diag->reconnects);
        draw_diag_row(g, 7, "RECONNECTS", buf, VSO_COL_TEXT_DIM);
    }
    else
    {
        (void)snprintf(buf, sizeof(buf), "%lu B", (unsigned long)diag->rtos_free_heap_bytes);
        draw_diag_row(g, 0, "RTOS FREE HEAP", buf, VSO_COL_GREEN);

        (void)snprintf(buf, sizeof(buf), "%lu B", (unsigned long)diag->rtos_min_heap_bytes);
        draw_diag_row(g, 1, "MIN FREE HEAP", buf, VSO_COL_CYAN);

        (void)snprintf(buf, sizeof(buf), "%u words", (unsigned)diag->rtos_proto_stack_hwm);
        draw_diag_row(g, 2, "PROTO STACK HWM", buf, VSO_COL_TEXT);

        (void)snprintf(buf, sizeof(buf), "%u words", (unsigned)diag->rtos_input_stack_hwm);
        draw_diag_row(g, 3, "INPUT STACK HWM", buf, VSO_COL_TEXT);

        (void)snprintf(buf, sizeof(buf), "%u words", (unsigned)diag->rtos_display_stack_hwm);
        draw_diag_row(g, 4, "DISP STACK HWM", buf, VSO_COL_TEXT);

        (void)snprintf(buf, sizeof(buf), "%u dev / %u sess",
                       (unsigned)state->device_count, (unsigned)state->session_count);
        draw_diag_row(g, 5, "AUDIO ITEMS", buf, VSO_COL_TEXT);

        (void)snprintf(buf, sizeof(buf), "%lu", (unsigned long)state->completed_snapshots);
        draw_diag_row(g, 6, "SNAPSHOTS", buf, VSO_COL_TEXT);

        const char *board = (diag->board_name != NULL && diag->board_name[0] != '\0')
                                ? diag->board_name
                                : "Embedded";
        (void)snprintf(buf, sizeof(buf), "%s [2/2]", board);
        draw_diag_row(g, 7, "BOARD", buf, VSO_COL_TEXT_DIM);
    }
}

/* ==== Strip Render Dispatch ============================================== */

static void render_strip_contents(
    vso_gfx_t                *g,
    const vso_client_app_t   *app,
    const vso_client_state_t *state,
    const vso_client_diag_t  *diag)
{
    if (app->display_sleeping)
    {
        vso_gfx_clear(g, VSO_COL_BLACK);
        return;
    }

    vso_gfx_clear(g, VSO_COL_BG);

    if (g->strip_y == 0u)
    {
        draw_header(g, app, diag);
        return;
    }
    if (g->strip_y >= 216u)
    {
        draw_footer(g, app->mode);
        return;
    }

    bool ready = (diag != NULL && diag->link_state == VSO_LINK_READY);
    if (!ready &&
        app->mode != VSO_APP_MODE_SETTINGS &&
        app->mode != VSO_APP_MODE_DIAGNOSTICS)
    {
        draw_waiting_overlay(g, diag);
        return;
    }

    switch (app->mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
            draw_mode_mixer_list(g, app, state);
            break;
        case VSO_APP_MODE_FOCUS_VU:
            draw_mode_focus_vu(g, state);
            break;
        case VSO_APP_MODE_FADER_BANK:
            draw_mode_fader_bank(g, app, state);
            break;
        case VSO_APP_MODE_SETTINGS:
            draw_mode_settings(g, app);
            break;
        case VSO_APP_MODE_DIAGNOSTICS:
            draw_mode_diagnostics(g, app, state, diag);
            break;
        default:
            break;
    }
}

/* ==== Public Functions =================================================== */

uint8_t vso_ui_render(
    const vso_ui_target_t    *target,
    const vso_client_app_t   *app,
    const vso_client_state_t *state,
    const vso_client_diag_t  *diag,
    uint16_t                  dirty_strips_mask)
{
    if (target == NULL || target->strip_buf_a == NULL || target->flush_fn == NULL ||
        app == NULL || state == NULL)
    {
        return 0u;
    }

    vso_client_diag_t zero_diag;
    if (diag == NULL)
    {
        memset(&zero_diag, 0, sizeof(zero_diag));
        diag = &zero_diag;
    }

    uint8_t rendered = 0u;
    for (uint8_t s = 0u; s < (uint8_t)VSO_UI_STRIP_COUNT; ++s)
    {
        if ((dirty_strips_mask & (uint16_t)(1u << s)) == 0u)
        {
            continue;
        }

        uint16_t *buf = ((rendered & 1u) != 0u && target->strip_buf_b != NULL)
                            ? target->strip_buf_b
                            : target->strip_buf_a;

        uint16_t y0 = (uint16_t)((uint16_t)s * VSO_UI_STRIP_H);
        uint16_t y1 = (uint16_t)(y0 + VSO_UI_STRIP_H - 1u);

        vso_gfx_t g;
        vso_gfx_begin_strip(&g, buf, VSO_UI_WIDTH, y0, VSO_UI_STRIP_H);
        render_strip_contents(&g, app, state, diag);

        target->flush_fn(0u, y0, (uint16_t)(VSO_UI_WIDTH - 1u), y1, buf, target->user_data);
        rendered++;
    }
    return rendered;
}

uint16_t vso_ui_peak_dirty_mask(vso_app_mode_t mode)
{
    switch (mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
            /* Strips 1..8 (y = 24..215) hold all 5 mixer rows. */
            return 0x01FEu;
        case VSO_APP_MODE_FOCUS_VU:
            /* Strips 6..7 (y = 144..191) hold the live peak meter bar. */
            return (uint16_t)((1u << 6u) | (1u << 7u));
        case VSO_APP_MODE_FADER_BANK:
            /* Strips 2..7 (y = 48..191) hold vertical VU meters. */
            return 0x00FCu;
        case VSO_APP_MODE_SETTINGS:
        case VSO_APP_MODE_DIAGNOSTICS:
        default:
            return 0u;
    }
}
