/**
 * @file client_state.c
 * @brief Implementation of the fixed-capacity C11 audio state mirror.
 */
#include <vso/client_core/client_state.h>
#include <vso/wire_protocol/codec.h>

#include <string.h>

/* ==== Internal Helpers =================================================== */

static void update_peak_sample(
    vso_uq1_15_t *peak,
    vso_uq1_15_t *peak_hold,
    uint16_t     *hold_age_ms,
    vso_uq1_15_t  new_peak)
{
    vso_uq1_15_t clamped = vso_uq1_15_clamp(new_peak);
    *peak = clamped;
    if (clamped >= *peak_hold)
    {
        *peak_hold   = clamped;
        *hold_age_ms = 0u;
    }
}

static bool decay_peak_hold(
    vso_uq1_15_t *peak,
    vso_uq1_15_t *peak_hold,
    uint16_t     *hold_age_ms,
    uint32_t      dt_ms)
{
    if (*peak_hold <= *peak)
    {
        if (*peak_hold < *peak)
        {
            *peak_hold   = *peak;
            *hold_age_ms = 0u;
            return true;
        }
        return false;
    }

    uint32_t age = (uint32_t)(*hold_age_ms) + dt_ms;
    if (age < VSO_CLIENT_PEAK_HOLD_MS)
    {
        *hold_age_ms = (uint16_t)age;
        return false;
    }

    *hold_age_ms = VSO_CLIENT_PEAK_HOLD_MS;

    /* Smooth decay: ~0.75 full-scale per second (24 UQ1.15 units per ms). */
    uint32_t drop = dt_ms * 24u;
    if (drop == 0u)
    {
        drop = 1u;
    }

    vso_uq1_15_t next = (*peak_hold > drop) ? (vso_uq1_15_t)(*peak_hold - drop) : 0u;
    if (next < *peak)
    {
        next = *peak;
    }

    if (next != *peak_hold)
    {
        *peak_hold = next;
        return true;
    }
    return false;
}

/* Rebuilds the deterministic flattened list: default device first (+ its sessions),
 * then remaining devices in handle order (+ their sessions), then orphan sessions. */
static void rebuild_item_list(vso_client_state_t *state)
{
    state->item_count = 0u;

    bool dev_added[VSO_CLIENT_MAX_DEVICES];
    bool sess_added[VSO_CLIENT_MAX_SESSIONS];
    memset(dev_added, 0, sizeof(dev_added));
    memset(sess_added, 0, sizeof(sess_added));

    /* Pass 0: default devices first; Pass 1: all remaining devices. */
    for (int pass = 0; pass < 2; ++pass)
    {
        for (uint8_t d = 0u; d < state->device_count; ++d)
        {
            if (dev_added[d])
            {
                continue;
            }
            bool is_def = (state->devices[d].is_default != 0u);
            if ((pass == 0 && !is_def) || (pass == 1 && is_def))
            {
                continue;
            }

            if (state->item_count < VSO_CLIENT_MAX_ITEMS)
            {
                vso_client_item_ref_t *ref = &state->items[state->item_count++];
                ref->is_device = true;
                ref->slot      = d;
                ref->handle    = state->devices[d].handle;
            }
            dev_added[d] = true;

            /* Append child sessions belonging to this device. */
            uint16_t dev_h = state->devices[d].handle;
            for (uint8_t s = 0u; s < state->session_count; ++s)
            {
                if (!sess_added[s] && state->sessions[s].device_handle == dev_h)
                {
                    if (state->item_count < VSO_CLIENT_MAX_ITEMS)
                    {
                        vso_client_item_ref_t *sref = &state->items[state->item_count++];
                        sref->is_device = false;
                        sref->slot      = s;
                        sref->handle    = state->sessions[s].handle;
                    }
                    sess_added[s] = true;
                }
            }
        }
    }

    /* Append any orphan sessions whose parent device is not present. */
    for (uint8_t s = 0u; s < state->session_count; ++s)
    {
        if (!sess_added[s] && state->item_count < VSO_CLIENT_MAX_ITEMS)
        {
            vso_client_item_ref_t *sref = &state->items[state->item_count++];
            sref->is_device = false;
            sref->slot      = s;
            sref->handle    = state->sessions[s].handle;
            sess_added[s]   = true;
        }
    }

    /* Reconcile selection cursor. */
    if (state->item_count == 0u)
    {
        state->has_selection      = false;
        state->selected_index     = 0u;
        state->selected_handle    = VSO_INVALID_HANDLE;
        state->selected_is_device = true;
        return;
    }

    if (state->has_selection)
    {
        for (uint8_t i = 0u; i < state->item_count; ++i)
        {
            if (state->items[i].is_device == state->selected_is_device &&
                state->items[i].handle == state->selected_handle)
            {
                state->selected_index = i;
                return;
            }
        }
    }

    /* Fall back to clamped previous index (or index 0). */
    uint8_t idx = state->selected_index;
    if (idx >= state->item_count)
    {
        idx = (uint8_t)(state->item_count - 1u);
    }
    state->has_selection      = true;
    state->selected_index     = idx;
    state->selected_is_device = state->items[idx].is_device;
    state->selected_handle    = state->items[idx].handle;
}

static void insert_or_update_device(vso_client_state_t *state, const vso_device_added_t *msg)
{
    vso_client_device_t *dev = vso_client_state_find_device(state, msg->device_handle);
    if (dev == NULL)
    {
        if (state->device_count >= VSO_CLIENT_MAX_DEVICES)
        {
            return;
        }
        dev = &state->devices[state->device_count++];
        memset(dev, 0, sizeof(*dev));
    }

    dev->handle     = msg->device_handle;
    dev->state      = msg->state;
    dev->is_default = msg->is_default;
    dev->volume     = vso_uq1_15_clamp(msg->volume);
    dev->is_muted   = msg->is_muted;
    vso_copy_name(dev->name, &dev->name_len, msg->name, msg->name_len);
}

static void remove_device(vso_client_state_t *state, uint16_t handle)
{
    for (uint8_t i = 0u; i < state->device_count; ++i)
    {
        if (state->devices[i].handle == handle)
        {
            for (uint8_t j = i; (uint8_t)(j + 1u) < state->device_count; ++j)
            {
                state->devices[j] = state->devices[j + 1u];
            }
            state->device_count--;
            break;
        }
    }

    /* Also drop sessions tied to the removed device so stale rows don't linger. */
    uint8_t dst = 0u;
    for (uint8_t i = 0u; i < state->session_count; ++i)
    {
        if (state->sessions[i].device_handle != handle)
        {
            if (dst != i)
            {
                state->sessions[dst] = state->sessions[i];
            }
            dst++;
        }
    }
    state->session_count = dst;
}

static void insert_or_update_session(vso_client_state_t *state, const vso_session_added_t *msg)
{
    vso_client_session_t *sess = vso_client_state_find_session(state, msg->session_handle);
    if (sess == NULL)
    {
        if (state->session_count >= VSO_CLIENT_MAX_SESSIONS)
        {
            return;
        }
        sess = &state->sessions[state->session_count++];
        memset(sess, 0, sizeof(*sess));
    }

    sess->handle             = msg->session_handle;
    sess->device_handle      = msg->device_handle;
    sess->process_id         = msg->process_id;
    sess->state              = msg->state;
    sess->control_capability = msg->control_capability;
    sess->is_system_sounds   = msg->is_system_sounds;
    sess->volume             = vso_uq1_15_clamp(msg->volume);
    sess->is_muted           = msg->is_muted;
    vso_copy_name(sess->name, &sess->name_len, msg->name, msg->name_len);
}

static void remove_session(vso_client_state_t *state, uint16_t handle)
{
    for (uint8_t i = 0u; i < state->session_count; ++i)
    {
        if (state->sessions[i].handle == handle)
        {
            for (uint8_t j = i; (uint8_t)(j + 1u) < state->session_count; ++j)
            {
                state->sessions[j] = state->sessions[j + 1u];
            }
            state->session_count--;
            break;
        }
    }
}

/* ==== Public Functions =================================================== */

void vso_client_state_init(vso_client_state_t *state)
{
    if (state == NULL)
    {
        return;
    }
    memset(state, 0, sizeof(*state));
}

void vso_client_state_clear(vso_client_state_t *state)
{
    if (state == NULL)
    {
        return;
    }
    uint32_t rev = state->revision + 1u;
    uint32_t snaps = state->completed_snapshots;
    memset(state, 0, sizeof(*state));
    state->revision            = rev;
    state->completed_snapshots = snaps;
}

bool vso_client_state_apply_message(vso_client_state_t *state, const vso_message_t *msg)
{
    if (state == NULL || msg == NULL)
    {
        return false;
    }

    switch ((vso_msg_type_t)msg->header.msg_type)
    {
        case VSO_MSG_SNAPSHOT_BEGIN:
            state->device_count         = 0u;
            state->session_count        = 0u;
            state->item_count           = 0u;
            state->snapshot_in_progress = true;
            state->active_snapshot_id   = msg->body.snapshot_begin.snapshot_id;
            state->revision++;
            return true;

        case VSO_MSG_SNAPSHOT_END:
            if (state->snapshot_in_progress &&
                msg->body.snapshot_end.snapshot_id == state->active_snapshot_id)
            {
                state->snapshot_in_progress = false;
                state->completed_snapshots++;
                rebuild_item_list(state);
                state->revision++;
                return true;
            }
            return false;

        case VSO_MSG_DEVICE_ADDED:
            insert_or_update_device(state, &msg->body.device_added);
            if (!state->snapshot_in_progress)
            {
                rebuild_item_list(state);
            }
            state->revision++;
            return true;

        case VSO_MSG_DEVICE_REMOVED:
            remove_device(state, msg->body.device_removed.device_handle);
            rebuild_item_list(state);
            state->revision++;
            return true;

        case VSO_MSG_DEVICE_UPDATED:
        {
            const vso_device_updated_t *u = &msg->body.device_updated;
            vso_client_device_t *dev = vso_client_state_find_device(state, u->device_handle);
            if (dev == NULL)
            {
                return false;
            }
            bool reorder = false;
            if ((u->field_mask & VSO_DEV_FIELD_NAME) != 0u)
            {
                vso_copy_name(dev->name, &dev->name_len, u->name, u->name_len);
            }
            if ((u->field_mask & VSO_DEV_FIELD_STATE) != 0u)
            {
                dev->state = u->state;
            }
            if ((u->field_mask & VSO_DEV_FIELD_DEFAULT) != 0u)
            {
                if (dev->is_default != u->is_default)
                {
                    dev->is_default = u->is_default;
                    reorder = true;
                }
            }
            if ((u->field_mask & VSO_DEV_FIELD_VOLUME) != 0u)
            {
                dev->volume = vso_uq1_15_clamp(u->volume);
            }
            if ((u->field_mask & VSO_DEV_FIELD_MUTE) != 0u)
            {
                dev->is_muted = u->is_muted;
            }
            if (reorder)
            {
                rebuild_item_list(state);
            }
            state->revision++;
            return true;
        }

        case VSO_MSG_SESSION_ADDED:
            insert_or_update_session(state, &msg->body.session_added);
            if (!state->snapshot_in_progress)
            {
                rebuild_item_list(state);
            }
            state->revision++;
            return true;

        case VSO_MSG_SESSION_REMOVED:
            remove_session(state, msg->body.session_removed.session_handle);
            rebuild_item_list(state);
            state->revision++;
            return true;

        case VSO_MSG_SESSION_UPDATED:
        {
            const vso_session_updated_t *u = &msg->body.session_updated;
            vso_client_session_t *sess = vso_client_state_find_session(state, u->session_handle);
            if (sess == NULL)
            {
                return false;
            }
            if ((u->field_mask & VSO_SESS_FIELD_NAME) != 0u)
            {
                vso_copy_name(sess->name, &sess->name_len, u->name, u->name_len);
            }
            if ((u->field_mask & VSO_SESS_FIELD_STATE) != 0u)
            {
                sess->state = u->state;
            }
            if ((u->field_mask & VSO_SESS_FIELD_CONTROL_CAPABILITY) != 0u)
            {
                sess->control_capability = u->control_capability;
            }
            if ((u->field_mask & VSO_SESS_FIELD_VOLUME) != 0u)
            {
                sess->volume = vso_uq1_15_clamp(u->volume);
            }
            if ((u->field_mask & VSO_SESS_FIELD_MUTE) != 0u)
            {
                sess->is_muted = u->is_muted;
            }
            state->revision++;
            return true;
        }

        case VSO_MSG_PEAK_BATCH:
        {
            const vso_peak_batch_t *batch = &msg->body.peak_batch;
            bool changed = false;
            for (uint8_t i = 0u; i < batch->count; ++i)
            {
                const vso_peak_entry_t *e = &batch->entries[i];
                if (e->kind == (uint8_t)VSO_PEAK_TARGET_DEVICE)
                {
                    vso_client_device_t *dev = vso_client_state_find_device(state, e->handle);
                    if (dev != NULL)
                    {
                        update_peak_sample(&dev->peak, &dev->peak_hold, &dev->peak_hold_age_ms, e->peak);
                        changed = true;
                    }
                }
                else if (e->kind == (uint8_t)VSO_PEAK_TARGET_SESSION)
                {
                    vso_client_session_t *sess = vso_client_state_find_session(state, e->handle);
                    if (sess != NULL)
                    {
                        update_peak_sample(&sess->peak, &sess->peak_hold, &sess->peak_hold_age_ms, e->peak);
                        changed = true;
                    }
                }
            }
            return changed;
        }

        default:
            return false;
    }
}

bool vso_client_state_tick_peaks(vso_client_state_t *state, uint32_t dt_ms)
{
    if (state == NULL || dt_ms == 0u)
    {
        return false;
    }

    bool changed = false;
    for (uint8_t d = 0u; d < state->device_count; ++d)
    {
        vso_client_device_t *dev = &state->devices[d];
        if (decay_peak_hold(&dev->peak, &dev->peak_hold, &dev->peak_hold_age_ms, dt_ms))
        {
            changed = true;
        }
    }
    for (uint8_t s = 0u; s < state->session_count; ++s)
    {
        vso_client_session_t *sess = &state->sessions[s];
        if (decay_peak_hold(&sess->peak, &sess->peak_hold, &sess->peak_hold_age_ms, dt_ms))
        {
            changed = true;
        }
    }
    return changed;
}

bool vso_client_state_move_selection(vso_client_state_t *state, int32_t delta)
{
    if (state == NULL || state->item_count == 0u || delta == 0)
    {
        return false;
    }

    int32_t next = (int32_t)state->selected_index + delta;
    if (next < 0)
    {
        next = 0;
    }
    else if (next >= (int32_t)state->item_count)
    {
        next = (int32_t)state->item_count - 1;
    }

    uint8_t next_idx = (uint8_t)next;
    if (state->has_selection && next_idx == state->selected_index)
    {
        return false;
    }

    state->has_selection      = true;
    state->selected_index     = next_idx;
    state->selected_is_device = state->items[next_idx].is_device;
    state->selected_handle    = state->items[next_idx].handle;
    return true;
}

bool vso_client_state_get_selected(
    const vso_client_state_t *state,
    vso_client_item_ref_t    *out_ref)
{
    if (state == NULL || out_ref == NULL || !state->has_selection ||
        state->selected_index >= state->item_count)
    {
        return false;
    }
    *out_ref = state->items[state->selected_index];
    return true;
}

vso_client_device_t *vso_client_state_find_device(
    vso_client_state_t *state,
    uint16_t            handle)
{
    if (state == NULL || handle == VSO_INVALID_HANDLE)
    {
        return NULL;
    }
    for (uint8_t i = 0u; i < state->device_count; ++i)
    {
        if (state->devices[i].handle == handle)
        {
            return &state->devices[i];
        }
    }
    return NULL;
}

const vso_client_device_t *vso_client_state_find_device_const(
    const vso_client_state_t *state,
    uint16_t                  handle)
{
    if (state == NULL || handle == VSO_INVALID_HANDLE)
    {
        return NULL;
    }
    for (uint8_t i = 0u; i < state->device_count; ++i)
    {
        if (state->devices[i].handle == handle)
        {
            return &state->devices[i];
        }
    }
    return NULL;
}

vso_client_session_t *vso_client_state_find_session(
    vso_client_state_t *state,
    uint16_t            handle)
{
    if (state == NULL || handle == VSO_INVALID_HANDLE)
    {
        return NULL;
    }
    for (uint8_t i = 0u; i < state->session_count; ++i)
    {
        if (state->sessions[i].handle == handle)
        {
            return &state->sessions[i];
        }
    }
    return NULL;
}

const vso_client_session_t *vso_client_state_find_session_const(
    const vso_client_state_t *state,
    uint16_t                  handle)
{
    if (state == NULL || handle == VSO_INVALID_HANDLE)
    {
        return NULL;
    }
    for (uint8_t i = 0u; i < state->session_count; ++i)
    {
        if (state->sessions[i].handle == handle)
        {
            return &state->sessions[i];
        }
    }
    return NULL;
}

uint8_t vso_uq1_15_to_percent(vso_uq1_15_t value)
{
    uint32_t clamped = (uint32_t)vso_uq1_15_clamp(value);
    uint32_t pct     = (clamped * 100u + (VSO_UQ1_15_ONE / 2u)) / VSO_UQ1_15_ONE;
    return (pct > 100u) ? 100u : (uint8_t)pct;
}

vso_uq1_15_t vso_uq1_15_from_percent(uint8_t percent)
{
    if (percent == 0u)
    {
        return VSO_UQ1_15_ZERO;
    }
    if (percent >= 100u)
    {
        return VSO_UQ1_15_ONE;
    }
    return (vso_uq1_15_t)(((uint32_t)percent * VSO_UQ1_15_ONE + 50u) / 100u);
}
