/**
 * @file codec.c
 * @brief Little-endian packet serialization, validation, and deserialization for `vso_message_t`.
 */
#include <vso/wire_protocol/codec.h>
#include <vso/wire_protocol/frame.h>

#include <string.h>

/* ==== Internal Little-Endian Writer / Reader Helpers ===================== */

/** @brief Bounds-checked cursor for little-endian packet serialization. */
typedef struct vso_writer
{
    uint8_t *buf;
    size_t   cap;
    size_t   pos;
} vso_writer_t;

/** @brief Bounds-checked cursor for little-endian packet deserialization. */
typedef struct vso_reader
{
    const uint8_t *buf;
    size_t         len;
    size_t         pos;
} vso_reader_t;

static bool
writer_u8(vso_writer_t *w, uint8_t v)
{
    if (w->pos + 1u > w->cap)
    {
        return false;
    }
    w->buf[w->pos++] = v;
    return true;
}

static bool
writer_bool_u8(vso_writer_t *w, uint8_t v)
{
    return writer_u8(w, (v != 0u) ? (uint8_t)1u : (uint8_t)0u);
}

static bool
writer_u16(vso_writer_t *w, uint16_t v)
{
    if (w->pos + 2u > w->cap)
    {
        return false;
    }
    w->buf[w->pos++] = (uint8_t)(v & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 8u) & 0xFFu);
    return true;
}

static bool
writer_u32(vso_writer_t *w, uint32_t v)
{
    if (w->pos + 4u > w->cap)
    {
        return false;
    }
    w->buf[w->pos++] = (uint8_t)(v & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 8u) & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 16u) & 0xFFu);
    w->buf[w->pos++] = (uint8_t)((v >> 24u) & 0xFFu);
    return true;
}

static bool
writer_bytes(vso_writer_t *w, const void *src, size_t n)
{
    if (n == 0u)
    {
        return true;
    }
    if ((src == NULL) || (w->pos + n > w->cap))
    {
        return false;
    }
    memcpy(&w->buf[w->pos], src, n);
    w->pos += n;
    return true;
}

static bool
reader_u8(vso_reader_t *r, uint8_t *out)
{
    if (r->pos + 1u > r->len)
    {
        return false;
    }
    *out = r->buf[r->pos++];
    return true;
}

static bool
reader_u16(vso_reader_t *r, uint16_t *out)
{
    if (r->pos + 2u > r->len)
    {
        return false;
    }
    uint16_t v = (uint16_t)((uint16_t)r->buf[r->pos] |
                            ((uint16_t)r->buf[r->pos + 1u] << 8u));
    r->pos += 2u;
    *out = v;
    return true;
}

static bool
reader_u32(vso_reader_t *r, uint32_t *out)
{
    if (r->pos + 4u > r->len)
    {
        return false;
    }
    uint32_t v = (uint32_t)r->buf[r->pos] |
                 ((uint32_t)r->buf[r->pos + 1u] << 8u) |
                 ((uint32_t)r->buf[r->pos + 2u] << 16u) |
                 ((uint32_t)r->buf[r->pos + 3u] << 24u);
    r->pos += 4u;
    *out = v;
    return true;
}

static bool
reader_bool_u8(vso_reader_t *r, uint8_t *out)
{
    uint8_t v = 0u;
    if (!reader_u8(r, &v) || (v > 1u))
    {
        return false;
    }
    *out = v;
    return true;
}

static bool
reader_uq1_15(vso_reader_t *r, vso_uq1_15_t *out)
{
    uint16_t v = 0u;
    if (!reader_u16(r, &v) || (v > VSO_UQ1_15_ONE))
    {
        return false;
    }
    *out = v;
    return true;
}

static bool
reader_name(vso_reader_t *r, char *dst, uint8_t *out_len)
{
    uint8_t n = 0u;
    if (!reader_u8(r, &n) || ((size_t)n > VSO_MAX_NAME_LEN))
    {
        return false;
    }
    if (r->pos + (size_t)n > r->len)
    {
        return false;
    }
    if (n > 0u)
    {
        memcpy(dst, &r->buf[r->pos], n);
        r->pos += n;
    }
    dst[n]   = '\0';
    *out_len = n;
    return true;
}

static bool
writer_name(vso_writer_t *w, const char *src, uint8_t name_len)
{
    if ((size_t)name_len > VSO_MAX_NAME_LEN)
    {
        return false;
    }
    return writer_u8(w, name_len) && writer_bytes(w, src, name_len);
}

static bool
is_valid_device_state(uint8_t s)
{
    return s <= (uint8_t)VSO_DEVICE_STATE_UNPLUGGED;
}

static bool
is_valid_session_state(uint8_t s)
{
    return s <= (uint8_t)VSO_SESSION_STATE_EXPIRED;
}

static bool
is_valid_control_capability(uint8_t c)
{
    return c <= (uint8_t)VSO_CONTROL_FULL;
}

/* ==== Public Functions =================================================== */

void
vso_copy_name(
    char       *dst,
    uint8_t    *out_len,
    const char *src,
    size_t      src_len)
{
    if ((dst == NULL) || (out_len == NULL))
    {
        return;
    }

    if ((src == NULL) || (src_len == 0u))
    {
        dst[0]   = '\0';
        *out_len = 0u;
        return;
    }

    size_t copy_len = (src_len > VSO_MAX_NAME_LEN) ? VSO_MAX_NAME_LEN : src_len;

    /* Avoid cutting in the middle of a multi-byte UTF-8 character. */
    if (src_len > VSO_MAX_NAME_LEN)
    {
        while ((copy_len > 0u) && (((uint8_t)src[copy_len] & 0xC0u) == 0x80u))
        {
            copy_len--;
        }
    }

    memcpy(dst, src, copy_len);
    dst[copy_len] = '\0';
    *out_len      = (uint8_t)copy_len;
}

vso_status_t
vso_encode_packet(
    const vso_message_t *msg,
    uint8_t             *out_buf,
    size_t               out_cap,
    size_t              *out_len)
{
    if ((msg == NULL) || (out_buf == NULL) || (out_len == NULL))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    if (out_cap < VSO_HEADER_SIZE)
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    size_t max_len = VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE;
    vso_writer_t w = {
        .buf = out_buf,
        .cap = (out_cap < max_len) ? out_cap : max_len,
        .pos = VSO_HEADER_SIZE
    };

    bool ok = false;

    switch ((vso_msg_type_t)msg->header.msg_type)
    {
    case VSO_MSG_CLIENT_HELLO:
        ok = writer_u16(&w, msg->body.client_hello.max_frame_size) &&
             writer_u16(&w, msg->body.client_hello.requested_peak_period_ms) &&
             writer_u32(&w, msg->body.client_hello.capabilities);
        break;

    case VSO_MSG_SERVER_HELLO:
        ok = writer_u16(&w, msg->body.server_hello.max_frame_size) &&
             writer_u16(&w, msg->body.server_hello.active_peak_period_ms) &&
             writer_u32(&w, msg->body.server_hello.session_epoch) &&
             writer_u32(&w, msg->body.server_hello.capabilities);
        break;

    case VSO_MSG_PING:
    case VSO_MSG_PONG:
        ok = writer_u32(&w, msg->body.ping_pong.timestamp_ms);
        break;

    case VSO_MSG_REQUEST_SNAPSHOT:
    case VSO_MSG_SERVER_GOODBYE:
        ok = true;
        break;

    case VSO_MSG_SNAPSHOT_BEGIN:
        ok = writer_u32(&w, msg->body.snapshot_begin.snapshot_id) &&
             writer_u16(&w, msg->body.snapshot_begin.device_count) &&
             writer_u16(&w, msg->body.snapshot_begin.session_count);
        break;

    case VSO_MSG_SNAPSHOT_END:
        ok = writer_u32(&w, msg->body.snapshot_end.snapshot_id);
        break;

    case VSO_MSG_ACK:
    case VSO_MSG_NACK:
        ok = writer_u8(&w, msg->body.ack.ref_seq) &&
             writer_u8(&w, msg->body.ack.ref_msg_type) &&
             writer_u8(&w, msg->body.ack.status);
        break;

    case VSO_MSG_DEVICE_ADDED:
    {
        const vso_device_added_t *d = &msg->body.device_added;
        if (!is_valid_device_state(d->state) || (d->volume > VSO_UQ1_15_ONE))
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        ok = writer_u16(&w, d->device_handle) &&
             writer_u8(&w, d->state) &&
             writer_bool_u8(&w, d->is_default) &&
             writer_u16(&w, d->volume) &&
             writer_bool_u8(&w, d->is_muted) &&
             writer_name(&w, d->name, d->name_len);
        break;
    }

    case VSO_MSG_DEVICE_REMOVED:
        ok = writer_u16(&w, msg->body.device_removed.device_handle);
        break;

    case VSO_MSG_DEVICE_UPDATED:
    {
        const vso_device_updated_t *d = &msg->body.device_updated;
        if ((d->field_mask == 0u) || ((d->field_mask & (uint8_t)(~VSO_DEV_FIELD_ALL_VALID)) != 0u))
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        ok = writer_u16(&w, d->device_handle) && writer_u8(&w, d->field_mask);
        if (ok && ((d->field_mask & VSO_DEV_FIELD_NAME) != 0u))
        {
            ok = writer_name(&w, d->name, d->name_len);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_STATE) != 0u))
        {
            ok = is_valid_device_state(d->state) && writer_u8(&w, d->state);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_DEFAULT) != 0u))
        {
            ok = writer_bool_u8(&w, d->is_default);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_VOLUME) != 0u))
        {
            ok = (d->volume <= VSO_UQ1_15_ONE) && writer_u16(&w, d->volume);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_MUTE) != 0u))
        {
            ok = writer_bool_u8(&w, d->is_muted);
        }
        break;
    }

    case VSO_MSG_SESSION_ADDED:
    {
        const vso_session_added_t *s = &msg->body.session_added;
        if (!is_valid_session_state(s->state) ||
            !is_valid_control_capability(s->control_capability) ||
            (s->volume > VSO_UQ1_15_ONE))
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        ok = writer_u16(&w, s->session_handle) &&
             writer_u16(&w, s->device_handle) &&
             writer_u32(&w, s->process_id) &&
             writer_u8(&w, s->state) &&
             writer_u8(&w, s->control_capability) &&
             writer_bool_u8(&w, s->is_system_sounds) &&
             writer_u16(&w, s->volume) &&
             writer_bool_u8(&w, s->is_muted) &&
             writer_name(&w, s->name, s->name_len);
        break;
    }

    case VSO_MSG_SESSION_REMOVED:
        ok = writer_u16(&w, msg->body.session_removed.session_handle);
        break;

    case VSO_MSG_SESSION_UPDATED:
    {
        const vso_session_updated_t *s = &msg->body.session_updated;
        if ((s->field_mask == 0u) || ((s->field_mask & (uint8_t)(~VSO_SESS_FIELD_ALL_VALID)) != 0u))
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        ok = writer_u16(&w, s->session_handle) && writer_u8(&w, s->field_mask);
        if (ok && ((s->field_mask & VSO_SESS_FIELD_NAME) != 0u))
        {
            ok = writer_name(&w, s->name, s->name_len);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_STATE) != 0u))
        {
            ok = is_valid_session_state(s->state) && writer_u8(&w, s->state);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_CONTROL_CAPABILITY) != 0u))
        {
            ok = is_valid_control_capability(s->control_capability) &&
                 writer_u8(&w, s->control_capability);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_VOLUME) != 0u))
        {
            ok = (s->volume <= VSO_UQ1_15_ONE) && writer_u16(&w, s->volume);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_MUTE) != 0u))
        {
            ok = writer_bool_u8(&w, s->is_muted);
        }
        break;
    }

    case VSO_MSG_PEAK_BATCH:
    {
        const vso_peak_batch_t *b = &msg->body.peak_batch;
        if ((size_t)b->count > VSO_MAX_PEAK_BATCH_ENTRIES)
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        ok = writer_u8(&w, b->count);
        for (uint8_t i = 0u; ok && (i < b->count); ++i)
        {
            const vso_peak_entry_t *e = &b->entries[i];
            if ((e->kind > (uint8_t)VSO_PEAK_TARGET_SESSION) || (e->peak > VSO_UQ1_15_ONE))
            {
                return VSO_STATUS_ERR_BAD_PAYLOAD;
            }
            ok = writer_u8(&w, e->kind) &&
                 writer_u16(&w, e->handle) &&
                 writer_u16(&w, e->peak);
        }
        break;
    }

    case VSO_MSG_SET_DEVICE_VOLUME:
    case VSO_MSG_SET_SESSION_VOLUME:
        if (msg->body.set_volume.volume > VSO_UQ1_15_ONE)
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        ok = writer_u16(&w, msg->body.set_volume.handle) &&
             writer_u16(&w, msg->body.set_volume.volume);
        break;

    case VSO_MSG_SET_DEVICE_MUTE:
    case VSO_MSG_SET_SESSION_MUTE:
        ok = writer_u16(&w, msg->body.set_mute.handle) &&
             writer_bool_u8(&w, msg->body.set_mute.is_muted);
        break;

    case VSO_MSG_SET_PEAK_PERIOD:
        ok = writer_u16(&w, msg->body.set_peak_period.period_ms);
        break;

    default:
        return VSO_STATUS_ERR_UNKNOWN_MSG;
    }

    if (!ok)
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    size_t payload_len = w.pos - VSO_HEADER_SIZE;
    uint8_t version    = (msg->header.version != 0u) ? msg->header.version : VSO_PROTOCOL_VERSION;

    out_buf[0] = version;
    out_buf[1] = msg->header.msg_type;
    out_buf[2] = msg->header.flags;
    out_buf[3] = msg->header.seq;
    out_buf[4] = (uint8_t)(payload_len & 0xFFu);
    out_buf[5] = (uint8_t)((payload_len >> 8u) & 0xFFu);

    *out_len = w.pos;
    return VSO_STATUS_OK;
}

vso_status_t
vso_decode_packet(
    const uint8_t *packet,
    size_t         packet_len,
    vso_message_t *out_msg)
{
    if ((packet == NULL) || (out_msg == NULL) || (packet_len < VSO_HEADER_SIZE))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    memset(out_msg, 0, sizeof(*out_msg));

    vso_reader_t r = {
        .buf = packet,
        .len = packet_len,
        .pos = 0u
    };

    if (!reader_u8(&r, &out_msg->header.version) ||
        !reader_u8(&r, &out_msg->header.msg_type) ||
        !reader_u8(&r, &out_msg->header.flags) ||
        !reader_u8(&r, &out_msg->header.seq) ||
        !reader_u16(&r, &out_msg->header.payload_len))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    if (out_msg->header.version != VSO_PROTOCOL_VERSION)
    {
        return VSO_STATUS_ERR_VERSION_MISMATCH;
    }

    if (((size_t)out_msg->header.payload_len > VSO_MAX_PAYLOAD_SIZE) ||
        ((VSO_HEADER_SIZE + (size_t)out_msg->header.payload_len) != packet_len))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    bool ok = false;

    switch ((vso_msg_type_t)out_msg->header.msg_type)
    {
    case VSO_MSG_CLIENT_HELLO:
        ok = reader_u16(&r, &out_msg->body.client_hello.max_frame_size) &&
             reader_u16(&r, &out_msg->body.client_hello.requested_peak_period_ms) &&
             reader_u32(&r, &out_msg->body.client_hello.capabilities);
        break;

    case VSO_MSG_SERVER_HELLO:
        ok = reader_u16(&r, &out_msg->body.server_hello.max_frame_size) &&
             reader_u16(&r, &out_msg->body.server_hello.active_peak_period_ms) &&
             reader_u32(&r, &out_msg->body.server_hello.session_epoch) &&
             reader_u32(&r, &out_msg->body.server_hello.capabilities);
        break;

    case VSO_MSG_PING:
    case VSO_MSG_PONG:
        ok = reader_u32(&r, &out_msg->body.ping_pong.timestamp_ms);
        break;

    case VSO_MSG_REQUEST_SNAPSHOT:
    case VSO_MSG_SERVER_GOODBYE:
        ok = true;
        break;

    case VSO_MSG_SNAPSHOT_BEGIN:
        ok = reader_u32(&r, &out_msg->body.snapshot_begin.snapshot_id) &&
             reader_u16(&r, &out_msg->body.snapshot_begin.device_count) &&
             reader_u16(&r, &out_msg->body.snapshot_begin.session_count);
        break;

    case VSO_MSG_SNAPSHOT_END:
        ok = reader_u32(&r, &out_msg->body.snapshot_end.snapshot_id);
        break;

    case VSO_MSG_ACK:
    case VSO_MSG_NACK:
        ok = reader_u8(&r, &out_msg->body.ack.ref_seq) &&
             reader_u8(&r, &out_msg->body.ack.ref_msg_type) &&
             reader_u8(&r, &out_msg->body.ack.status);
        break;

    case VSO_MSG_DEVICE_ADDED:
    {
        vso_device_added_t *d = &out_msg->body.device_added;
        ok = reader_u16(&r, &d->device_handle) &&
             reader_u8(&r, &d->state) && is_valid_device_state(d->state) &&
             reader_bool_u8(&r, &d->is_default) &&
             reader_uq1_15(&r, &d->volume) &&
             reader_bool_u8(&r, &d->is_muted) &&
             reader_name(&r, d->name, &d->name_len);
        break;
    }

    case VSO_MSG_DEVICE_REMOVED:
        ok = reader_u16(&r, &out_msg->body.device_removed.device_handle);
        break;

    case VSO_MSG_DEVICE_UPDATED:
    {
        vso_device_updated_t *d = &out_msg->body.device_updated;
        ok = reader_u16(&r, &d->device_handle) && reader_u8(&r, &d->field_mask);
        if (!ok || (d->field_mask == 0u) ||
            ((d->field_mask & (uint8_t)(~VSO_DEV_FIELD_ALL_VALID)) != 0u))
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_NAME) != 0u))
        {
            ok = reader_name(&r, d->name, &d->name_len);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_STATE) != 0u))
        {
            ok = reader_u8(&r, &d->state) && is_valid_device_state(d->state);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_DEFAULT) != 0u))
        {
            ok = reader_bool_u8(&r, &d->is_default);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_VOLUME) != 0u))
        {
            ok = reader_uq1_15(&r, &d->volume);
        }
        if (ok && ((d->field_mask & VSO_DEV_FIELD_MUTE) != 0u))
        {
            ok = reader_bool_u8(&r, &d->is_muted);
        }
        break;
    }

    case VSO_MSG_SESSION_ADDED:
    {
        vso_session_added_t *s = &out_msg->body.session_added;
        ok = reader_u16(&r, &s->session_handle) &&
             reader_u16(&r, &s->device_handle) &&
             reader_u32(&r, &s->process_id) &&
             reader_u8(&r, &s->state) && is_valid_session_state(s->state) &&
             reader_u8(&r, &s->control_capability) && is_valid_control_capability(s->control_capability) &&
             reader_bool_u8(&r, &s->is_system_sounds) &&
             reader_uq1_15(&r, &s->volume) &&
             reader_bool_u8(&r, &s->is_muted) &&
             reader_name(&r, s->name, &s->name_len);
        break;
    }

    case VSO_MSG_SESSION_REMOVED:
        ok = reader_u16(&r, &out_msg->body.session_removed.session_handle);
        break;

    case VSO_MSG_SESSION_UPDATED:
    {
        vso_session_updated_t *s = &out_msg->body.session_updated;
        ok = reader_u16(&r, &s->session_handle) && reader_u8(&r, &s->field_mask);
        if (!ok || (s->field_mask == 0u) ||
            ((s->field_mask & (uint8_t)(~VSO_SESS_FIELD_ALL_VALID)) != 0u))
        {
            return VSO_STATUS_ERR_BAD_PAYLOAD;
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_NAME) != 0u))
        {
            ok = reader_name(&r, s->name, &s->name_len);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_STATE) != 0u))
        {
            ok = reader_u8(&r, &s->state) && is_valid_session_state(s->state);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_CONTROL_CAPABILITY) != 0u))
        {
            ok = reader_u8(&r, &s->control_capability) &&
                 is_valid_control_capability(s->control_capability);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_VOLUME) != 0u))
        {
            ok = reader_uq1_15(&r, &s->volume);
        }
        if (ok && ((s->field_mask & VSO_SESS_FIELD_MUTE) != 0u))
        {
            ok = reader_bool_u8(&r, &s->is_muted);
        }
        break;
    }

    case VSO_MSG_PEAK_BATCH:
    {
        vso_peak_batch_t *b = &out_msg->body.peak_batch;
        ok = reader_u8(&r, &b->count) && ((size_t)b->count <= VSO_MAX_PEAK_BATCH_ENTRIES);
        for (uint8_t i = 0u; ok && (i < b->count); ++i)
        {
            vso_peak_entry_t *e = &b->entries[i];
            ok = reader_u8(&r, &e->kind) &&
                 (e->kind <= (uint8_t)VSO_PEAK_TARGET_SESSION) &&
                 reader_u16(&r, &e->handle) &&
                 reader_uq1_15(&r, &e->peak);
        }
        break;
    }

    case VSO_MSG_SET_DEVICE_VOLUME:
    case VSO_MSG_SET_SESSION_VOLUME:
        ok = reader_u16(&r, &out_msg->body.set_volume.handle) &&
             reader_uq1_15(&r, &out_msg->body.set_volume.volume);
        break;

    case VSO_MSG_SET_DEVICE_MUTE:
    case VSO_MSG_SET_SESSION_MUTE:
        ok = reader_u16(&r, &out_msg->body.set_mute.handle) &&
             reader_bool_u8(&r, &out_msg->body.set_mute.is_muted);
        break;

    case VSO_MSG_SET_PEAK_PERIOD:
        ok = reader_u16(&r, &out_msg->body.set_peak_period.period_ms);
        break;

    default:
        return VSO_STATUS_ERR_UNKNOWN_MSG;
    }

    if (!ok || (r.pos != r.len))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    return VSO_STATUS_OK;
}

vso_status_t
vso_encode_message(
    const vso_message_t *msg,
    uint8_t             *out_frame,
    size_t               out_cap,
    size_t              *out_len)
{
    uint8_t packet[VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE];
    size_t  packet_len = 0u;

    vso_status_t status = vso_encode_packet(msg, packet, sizeof(packet), &packet_len);
    if (status != VSO_STATUS_OK)
    {
        return status;
    }

    if (!vso_frame_encode(packet, packet_len, out_frame, out_cap, out_len))
    {
        return VSO_STATUS_ERR_BAD_PAYLOAD;
    }

    return VSO_STATUS_OK;
}
