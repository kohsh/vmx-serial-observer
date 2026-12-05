/**
 * @file client_app.c
 * @brief Implementation of the embedded client application mode and input controller.
 */
#include <vso/client_core/client_app.h>

#include <string.h>

/* ==== Constants ========================================================== */

static const uint16_t kPeakPeriodOptions[] = { 20u, 50u, 100u, 0u };
static const uint8_t  kVolStepOptions[]    = { 1u, 2u, 5u };

#define MIXER_LIST_VISIBLE_ROWS  (5u)
#define FADER_BANK_VISIBLE_COLS  (4u)

/* ==== Helpers ============================================================ */

static uint8_t clamp_u8_add(uint8_t val, int32_t delta, uint8_t lo, uint8_t hi)
{
    int32_t next = (int32_t)val + delta;
    if (next < (int32_t)lo)
    {
        return lo;
    }
    if (next > (int32_t)hi)
    {
        return hi;
    }
    return (uint8_t)next;
}

static void adjust_selected_volume(
    const vso_client_app_t *app,
    vso_client_proto_t     *proto,
    int32_t                 detent_delta,
    uint32_t                now_ms,
    vso_client_app_actions_t *actions)
{
    if (proto == NULL || proto->state == NULL || detent_delta == 0)
    {
        return;
    }

    vso_client_item_ref_t ref;
    if (!vso_client_state_get_selected(proto->state, &ref))
    {
        return;
    }

    int32_t step = (int32_t)vso_client_app_vol_step_pct(app) * detent_delta;

    if (ref.is_device)
    {
        vso_client_device_t *dev = &proto->state->devices[ref.slot];
        uint8_t cur_pct  = vso_uq1_15_to_percent(dev->volume);
        uint8_t next_pct = clamp_u8_add(cur_pct, step, 0u, 100u);
        vso_uq1_15_t next_val = vso_uq1_15_from_percent(next_pct);
        if (next_val != dev->volume)
        {
            vso_client_proto_request_volume(proto, true, dev->handle, next_val, now_ms);
            actions->ui_dirty = true;
        }
    }
    else
    {
        vso_client_session_t *sess = &proto->state->sessions[ref.slot];
        if (sess->control_capability == (uint8_t)VSO_CONTROL_UNSUPPORTED)
        {
            return;
        }
        uint8_t cur_pct  = vso_uq1_15_to_percent(sess->volume);
        uint8_t next_pct = clamp_u8_add(cur_pct, step, 0u, 100u);
        vso_uq1_15_t next_val = vso_uq1_15_from_percent(next_pct);
        if (next_val != sess->volume)
        {
            vso_client_proto_request_volume(proto, false, sess->handle, next_val, now_ms);
            actions->ui_dirty = true;
        }
    }
}

static void toggle_selected_mute(
    vso_client_proto_t       *proto,
    vso_client_app_actions_t *actions)
{
    if (proto == NULL || proto->state == NULL)
    {
        return;
    }

    vso_client_item_ref_t ref;
    if (!vso_client_state_get_selected(proto->state, &ref))
    {
        return;
    }

    if (ref.is_device)
    {
        vso_client_device_t *dev = &proto->state->devices[ref.slot];
        bool next_mute = (dev->is_muted == 0u);
        (void)vso_client_proto_send_mute(proto, true, dev->handle, next_mute);
        actions->ui_dirty = true;
    }
    else
    {
        vso_client_session_t *sess = &proto->state->sessions[ref.slot];
        if (sess->control_capability == (uint8_t)VSO_CONTROL_UNSUPPORTED)
        {
            return;
        }
        bool next_mute = (sess->is_muted == 0u);
        (void)vso_client_proto_send_mute(proto, false, sess->handle, next_mute);
        actions->ui_dirty = true;
    }
}

static void handle_settings_vol_delta(
    vso_client_app_t         *app,
    vso_client_proto_t       *proto,
    int32_t                   delta,
    vso_client_app_actions_t *actions)
{
    if (delta == 0)
    {
        return;
    }

    int32_t dir = (delta > 0) ? 1 : -1;

    switch ((vso_setting_item_t)app->settings_cursor)
    {
        case VSO_SETTING_PEAK_RATE:
        {
            uint8_t max_idx = (uint8_t)(sizeof(kPeakPeriodOptions) / sizeof(kPeakPeriodOptions[0]) - 1u);
            uint8_t next = clamp_u8_add(app->settings.peak_period_idx, dir, 0u, max_idx);
            if (next != app->settings.peak_period_idx)
            {
                app->settings.peak_period_idx = next;
                if (proto != NULL)
                {
                    (void)vso_client_proto_send_peak_period(proto, kPeakPeriodOptions[next]);
                }
                actions->ui_dirty = true;
            }
            break;
        }

        case VSO_SETTING_VOL_STEP:
        {
            uint8_t max_idx = (uint8_t)(sizeof(kVolStepOptions) / sizeof(kVolStepOptions[0]) - 1u);
            uint8_t next = clamp_u8_add(app->settings.vol_step_idx, dir, 0u, max_idx);
            if (next != app->settings.vol_step_idx)
            {
                app->settings.vol_step_idx = next;
                actions->ui_dirty = true;
            }
            break;
        }

        case VSO_SETTING_BACKLIGHT:
        {
            uint8_t next = clamp_u8_add(app->settings.backlight_pct, delta * 10, 10u, 100u);
            if (next != app->settings.backlight_pct)
            {
                app->settings.backlight_pct     = next;
                actions->backlight_changed      = true;
                actions->ui_dirty               = true;
            }
            break;
        }

        case VSO_SETTING_RESYNC:
        default:
            break;
    }
}

/* ==== Public Functions =================================================== */

void vso_client_app_init(vso_client_app_t *app)
{
    if (app == NULL)
    {
        return;
    }
    memset(app, 0, sizeof(*app));
    app->mode                     = VSO_APP_MODE_MIXER_LIST;
    app->settings.peak_period_idx = 1u;   /* 50 ms (20 Hz) */
    app->settings.vol_step_idx    = 1u;   /* 2% per detent */
    app->settings.backlight_pct   = 100u; /* Full brightness */
}

uint16_t vso_client_app_peak_period_ms(const vso_client_app_t *app)
{
    if (app == NULL)
    {
        return VSO_CLIENT_DEFAULT_PEAK_MS;
    }
    uint8_t idx = app->settings.peak_period_idx;
    if (idx >= (uint8_t)(sizeof(kPeakPeriodOptions) / sizeof(kPeakPeriodOptions[0])))
    {
        idx = 1u;
    }
    return kPeakPeriodOptions[idx];
}

uint8_t vso_client_app_vol_step_pct(const vso_client_app_t *app)
{
    if (app == NULL)
    {
        return 2u;
    }
    uint8_t idx = app->settings.vol_step_idx;
    if (idx >= (uint8_t)(sizeof(kVolStepOptions) / sizeof(kVolStepOptions[0])))
    {
        idx = 1u;
    }
    return kVolStepOptions[idx];
}

uint8_t vso_client_app_effective_backlight(const vso_client_app_t *app)
{
    if (app == NULL || app->display_sleeping)
    {
        return 0u;
    }
    return app->settings.backlight_pct;
}

vso_client_app_actions_t vso_client_app_handle_input(
    vso_client_app_t        *app,
    vso_client_proto_t      *proto,
    const vso_input_event_t *event,
    uint32_t                 now_ms)
{
    vso_client_app_actions_t actions;
    memset(&actions, 0, sizeof(actions));

    if (app == NULL || event == NULL || event->kind == VSO_INPUT_NONE)
    {
        actions.effective_backlight_pct = vso_client_app_effective_backlight(app);
        return actions;
    }

    /* Any input wakes the display from sleep without altering volume/mute. */
    if (app->display_sleeping)
    {
        app->display_sleeping           = false;
        actions.ui_dirty                = true;
        actions.full_redraw             = true;
        actions.backlight_changed       = true;
        actions.effective_backlight_pct = app->settings.backlight_pct;
        return actions;
    }

    if (event->kind == VSO_INPUT_MODE_LONG_PRESS)
    {
        app->display_sleeping           = true;
        actions.ui_dirty                = true;
        actions.full_redraw             = true;
        actions.backlight_changed       = true;
        actions.effective_backlight_pct = 0u;
        return actions;
    }

    if (event->kind == VSO_INPUT_MODE_PRESS)
    {
        app->mode           = (vso_app_mode_t)(((uint8_t)app->mode + 1u) % (uint8_t)VSO_APP_MODE_COUNT);
        actions.ui_dirty    = true;
        actions.full_redraw = true;
        actions.effective_backlight_pct = app->settings.backlight_pct;
        if (proto != NULL && proto->state != NULL)
        {
            vso_client_app_sync_scroll(app, proto->state);
        }
        return actions;
    }

    /* Mode-specific handling for NAV_DELTA, VOL_DELTA, and MUTE_PRESS. */
    switch (app->mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
        case VSO_APP_MODE_FOCUS_VU:
        case VSO_APP_MODE_FADER_BANK:
            if (event->kind == VSO_INPUT_NAV_DELTA)
            {
                if (proto != NULL && proto->state != NULL &&
                    vso_client_state_move_selection(proto->state, event->delta))
                {
                    vso_client_app_sync_scroll(app, proto->state);
                    actions.ui_dirty = true;
                }
            }
            else if (event->kind == VSO_INPUT_VOL_DELTA)
            {
                adjust_selected_volume(app, proto, event->delta, now_ms, &actions);
            }
            else if (event->kind == VSO_INPUT_MUTE_PRESS)
            {
                toggle_selected_mute(proto, &actions);
            }
            break;

        case VSO_APP_MODE_SETTINGS:
            if (event->kind == VSO_INPUT_NAV_DELTA)
            {
                uint8_t next = clamp_u8_add(
                    app->settings_cursor,
                    event->delta,
                    0u,
                    (uint8_t)(VSO_SETTING_COUNT - 1u));
                if (next != app->settings_cursor)
                {
                    app->settings_cursor = next;
                    actions.ui_dirty     = true;
                }
            }
            else if (event->kind == VSO_INPUT_VOL_DELTA)
            {
                handle_settings_vol_delta(app, proto, event->delta, &actions);
            }
            else if (event->kind == VSO_INPUT_MUTE_PRESS)
            {
                if (app->settings_cursor == (uint8_t)VSO_SETTING_RESYNC && proto != NULL)
                {
                    (void)vso_client_proto_send_snapshot_request(proto);
                    actions.ui_dirty = true;
                }
            }
            break;

        case VSO_APP_MODE_DIAGNOSTICS:
            if (event->kind == VSO_INPUT_NAV_DELTA)
            {
                uint8_t next = clamp_u8_add(app->diag_scroll, event->delta, 0u, 1u);
                if (next != app->diag_scroll)
                {
                    app->diag_scroll = next;
                    actions.ui_dirty = true;
                }
            }
            else if (event->kind == VSO_INPUT_MUTE_PRESS && proto != NULL)
            {
                (void)vso_client_proto_send_ping(proto, now_ms);
                actions.ui_dirty = true;
            }
            break;

        default:
            break;
    }

    actions.effective_backlight_pct = vso_client_app_effective_backlight(app);
    return actions;
}

void vso_client_app_sync_scroll(
    vso_client_app_t         *app,
    const vso_client_state_t *state)
{
    if (app == NULL || state == NULL)
    {
        return;
    }

    if (state->item_count == 0u || !state->has_selection)
    {
        app->list_scroll_top   = 0u;
        app->fader_scroll_left = 0u;
        return;
    }

    uint8_t sel = state->selected_index;

    /* Keep selection visible inside Mixer List window. */
    if (sel < app->list_scroll_top)
    {
        app->list_scroll_top = sel;
    }
    else if (sel >= (uint8_t)(app->list_scroll_top + MIXER_LIST_VISIBLE_ROWS))
    {
        app->list_scroll_top = (uint8_t)(sel - MIXER_LIST_VISIBLE_ROWS + 1u);
    }

    /* Keep selection visible inside 4-strip Fader Bank window. */
    if (sel < app->fader_scroll_left)
    {
        app->fader_scroll_left = sel;
    }
    else if (sel >= (uint8_t)(app->fader_scroll_left + FADER_BANK_VISIBLE_COLS))
    {
        app->fader_scroll_left = (uint8_t)(sel - FADER_BANK_VISIBLE_COLS + 1u);
    }
}

const char *vso_app_mode_name(vso_app_mode_t mode)
{
    switch (mode)
    {
        case VSO_APP_MODE_MIXER_LIST:  return "MIXER";
        case VSO_APP_MODE_FOCUS_VU:    return "FOCUS VU";
        case VSO_APP_MODE_FADER_BANK:  return "FADERS";
        case VSO_APP_MODE_SETTINGS:    return "SETTINGS";
        case VSO_APP_MODE_DIAGNOSTICS: return "DIAG";
        default:                       return "UNKNOWN";
    }
}
