/**
 * @file client_proto.c
 * @brief Implementation of the C11 embedded client protocol state machine.
 */
#include <vso/client_core/client_proto.h>
#include <vso/wire_protocol/codec.h>

#include <string.h>

/* ==== Internal Helpers =================================================== */

static bool send_message(vso_client_proto_t *proto, vso_message_t *msg)
{
    if (proto == NULL || proto->tx_fn == NULL)
    {
        return false;
    }

    msg->header.version = VSO_PROTOCOL_VERSION;
    msg->header.seq     = proto->tx_seq++;

    size_t frame_len = 0u;
    if (vso_encode_message(msg, proto->tx_frame_buf, sizeof(proto->tx_frame_buf), &frame_len) != VSO_STATUS_OK)
    {
        return false;
    }

    if (proto->tx_fn(proto->tx_frame_buf, frame_len, proto->tx_user_data))
    {
        proto->diag.tx_frames++;
        return true;
    }
    return false;
}

static bool send_client_hello(vso_client_proto_t *proto, uint32_t now_ms)
{
    vso_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msg_type                       = (uint8_t)VSO_MSG_CLIENT_HELLO;
    msg.header.flags                          = VSO_FLAG_NONE;
    msg.body.client_hello.max_frame_size      = (uint16_t)VSO_MAX_ENCODED_FRAME_SIZE;
    msg.body.client_hello.requested_peak_period_ms = proto->requested_peak_period_ms;
    msg.body.client_hello.capabilities        = 0u;

    proto->last_hello_tx_ms = now_ms;
    if (proto->link_state == VSO_LINK_DISCONNECTED)
    {
        proto->link_state      = VSO_LINK_HANDSHAKING;
        proto->diag.link_state = VSO_LINK_HANDSHAKING;
        proto->state_dirty     = true;
    }
    return send_message(proto, &msg);
}

static void flush_pending_volume(vso_client_proto_t *proto, uint32_t now_ms)
{
    if (!proto->vol_pending)
    {
        return;
    }

    vso_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msg_type = proto->vol_pending_is_device
                              ? (uint8_t)VSO_MSG_SET_DEVICE_VOLUME
                              : (uint8_t)VSO_MSG_SET_SESSION_VOLUME;
    msg.header.flags    = VSO_FLAG_NONE;
    msg.body.set_volume.handle = proto->vol_pending_handle;
    msg.body.set_volume.volume = vso_uq1_15_clamp(proto->vol_pending_value);

    proto->vol_pending    = false;
    proto->last_vol_tx_ms = now_ms;

    if (proto->link_state == VSO_LINK_READY)
    {
        (void)send_message(proto, &msg);
    }
}

typedef struct rx_ctx
{
    vso_client_proto_t *proto;
    uint32_t            now_ms;
} rx_ctx_t;

static void on_decoded_frame(const uint8_t *packet, size_t packet_len, void *user_data)
{
    rx_ctx_t           *ctx   = (rx_ctx_t *)user_data;
    vso_client_proto_t *proto = ctx->proto;

    vso_message_t msg;
    if (vso_decode_packet(packet, packet_len, &msg) != VSO_STATUS_OK)
    {
        proto->diag.rx_decode_errors++;
        return;
    }

    proto->last_rx_ms = ctx->now_ms;
    proto->rx_seen    = true;

    switch ((vso_msg_type_t)msg.header.msg_type)
    {
        case VSO_MSG_SERVER_HELLO:
            proto->diag.session_epoch         = msg.body.server_hello.session_epoch;
            proto->diag.active_peak_period_ms = msg.body.server_hello.active_peak_period_ms;
            proto->link_state                 = VSO_LINK_SYNCING;
            proto->diag.link_state            = VSO_LINK_SYNCING;
            proto->last_ping_tx_ms            = ctx->now_ms;
            proto->state_dirty                = true;
            break;

        case VSO_MSG_PING:
        {
            vso_message_t pong;
            memset(&pong, 0, sizeof(pong));
            pong.header.msg_type           = (uint8_t)VSO_MSG_PONG;
            pong.header.flags              = VSO_FLAG_NONE;
            pong.body.ping_pong.timestamp_ms = msg.body.ping_pong.timestamp_ms;
            (void)send_message(proto, &pong);
            break;
        }

        case VSO_MSG_PONG:
        {
            uint32_t sent = msg.body.ping_pong.timestamp_ms;
            proto->diag.last_rtt_ms = (ctx->now_ms >= sent) ? (ctx->now_ms - sent) : 0u;
            break;
        }

        case VSO_MSG_ACK:
            proto->diag.acks_ok++;
            break;

        case VSO_MSG_NACK:
            proto->diag.nacks++;
            break;

        case VSO_MSG_SERVER_GOODBYE:
            (void)vso_client_proto_notify_link_down(proto, ctx->now_ms);
            proto->state_dirty = true;
            break;

        case VSO_MSG_SNAPSHOT_BEGIN:
            if (proto->state != NULL && vso_client_state_apply_message(proto->state, &msg))
            {
                proto->state_dirty = true;
            }
            if (proto->link_state == VSO_LINK_HANDSHAKING)
            {
                proto->link_state      = VSO_LINK_SYNCING;
                proto->diag.link_state = VSO_LINK_SYNCING;
                proto->state_dirty     = true;
            }
            break;

        case VSO_MSG_SNAPSHOT_END:
            if (proto->state != NULL && vso_client_state_apply_message(proto->state, &msg))
            {
                proto->state_dirty = true;
            }
            proto->link_state      = VSO_LINK_READY;
            proto->diag.link_state = VSO_LINK_READY;
            proto->state_dirty     = true;
            break;

        default:
            if (proto->state != NULL && vso_client_state_apply_message(proto->state, &msg))
            {
                proto->state_dirty = true;
            }
            break;
    }
}

/* ==== Public Functions =================================================== */

void vso_client_proto_init(
    vso_client_proto_t *proto,
    vso_client_state_t *state,
    vso_client_tx_fn    tx_fn,
    void               *tx_user_data)
{
    if (proto == NULL)
    {
        return;
    }
    memset(proto, 0, sizeof(*proto));
    vso_frame_decoder_init(&proto->decoder);

    proto->state                    = state;
    proto->tx_fn                    = tx_fn;
    proto->tx_user_data             = tx_user_data;
    proto->link_state               = VSO_LINK_DISCONNECTED;
    proto->diag.link_state          = VSO_LINK_DISCONNECTED;
    proto->requested_peak_period_ms = VSO_CLIENT_DEFAULT_PEAK_MS;
    /* Force immediate CLIENT_HELLO on first tick even at now_ms == 0. */
    proto->last_hello_tx_ms         = (uint32_t)(0u - VSO_CLIENT_HELLO_RETRY_MS);
    proto->last_vol_tx_ms           = (uint32_t)(0u - VSO_CLIENT_VOL_COALESCE_MS);
}

bool vso_client_proto_feed_bytes(
    vso_client_proto_t *proto,
    const uint8_t      *data,
    size_t              len,
    uint32_t            now_ms)
{
    if (proto == NULL || data == NULL || len == 0u)
    {
        return false;
    }

    proto->state_dirty = false;
    rx_ctx_t ctx;
    ctx.proto  = proto;
    ctx.now_ms = now_ms;

    vso_frame_decoder_feed(&proto->decoder, data, len, on_decoded_frame, &ctx);
    return proto->state_dirty;
}

bool vso_client_proto_tick(vso_client_proto_t *proto, uint32_t now_ms)
{
    if (proto == NULL)
    {
        return false;
    }

    proto->state_dirty = false;

    if (proto->link_state == VSO_LINK_DISCONNECTED ||
        proto->link_state == VSO_LINK_HANDSHAKING)
    {
        if ((now_ms - proto->last_hello_tx_ms) >= VSO_CLIENT_HELLO_RETRY_MS)
        {
            (void)send_client_hello(proto, now_ms);
        }
        return proto->state_dirty;
    }

    /* Connected (SYNCING or READY): check link timeout. */
    if (proto->rx_seen && (now_ms - proto->last_rx_ms) >= VSO_CLIENT_LINK_TIMEOUT_MS)
    {
        (void)vso_client_proto_notify_link_down(proto, now_ms);
        (void)send_client_hello(proto, now_ms);
        return true;
    }

    /* Flush any coalesced volume command once throttle window elapses. */
    if (proto->vol_pending &&
        (now_ms - proto->last_vol_tx_ms) >= VSO_CLIENT_VOL_COALESCE_MS)
    {
        flush_pending_volume(proto, now_ms);
    }

    /* Periodic keepalive PING when READY. */
    if (proto->link_state == VSO_LINK_READY &&
        (now_ms - proto->last_ping_tx_ms) >= VSO_CLIENT_PING_INTERVAL_MS)
    {
        (void)vso_client_proto_send_ping(proto, now_ms);
    }

    return proto->state_dirty;
}

bool vso_client_proto_notify_link_down(vso_client_proto_t *proto, uint32_t now_ms)
{
    if (proto == NULL)
    {
        return false;
    }

    bool was_active = (proto->link_state == VSO_LINK_SYNCING || proto->link_state == VSO_LINK_READY);
    bool changed    = (proto->link_state != VSO_LINK_DISCONNECTED);

    proto->link_state      = VSO_LINK_DISCONNECTED;
    proto->diag.link_state = VSO_LINK_DISCONNECTED;
    if (was_active)
    {
        proto->diag.reconnects++;
    }
    proto->vol_pending      = false;
    proto->rx_seen          = false;
    /* Pace next automatic CLIENT_HELLO retry cleanly from now_ms. */
    proto->last_hello_tx_ms = now_ms;
    vso_frame_decoder_reset(&proto->decoder);
    if (proto->state != NULL)
    {
        vso_client_state_clear(proto->state);
    }
    if (changed)
    {
        proto->state_dirty = true;
    }
    return changed;
}

bool vso_client_proto_request_hello_now(vso_client_proto_t *proto, uint32_t now_ms)
{
    if (proto == NULL)
    {
        return false;
    }
    if (proto->link_state != VSO_LINK_DISCONNECTED &&
        proto->link_state != VSO_LINK_HANDSHAKING)
    {
        return false;
    }
    proto->state_dirty = false;
    bool sent = send_client_hello(proto, now_ms);
    return sent || proto->state_dirty;
}

void vso_client_proto_request_volume(
    vso_client_proto_t *proto,
    bool                is_device,
    uint16_t            handle,
    vso_uq1_15_t        volume,
    uint32_t            now_ms)
{
    if (proto == NULL || handle == VSO_INVALID_HANDLE)
    {
        return;
    }

    vso_uq1_15_t clamped = vso_uq1_15_clamp(volume);

    /* Apply optimistically to local mirror so UI responds on the very next frame. */
    if (proto->state != NULL)
    {
        if (is_device)
        {
            vso_client_device_t *dev = vso_client_state_find_device(proto->state, handle);
            if (dev != NULL)
            {
                dev->volume = clamped;
                proto->state->revision++;
            }
        }
        else
        {
            vso_client_session_t *sess = vso_client_state_find_session(proto->state, handle);
            if (sess != NULL)
            {
                sess->volume = clamped;
                proto->state->revision++;
            }
        }
    }

    /* If target switched while a previous target's volume was pending, flush the old one first. */
    if (proto->vol_pending &&
        (proto->vol_pending_is_device != is_device || proto->vol_pending_handle != handle))
    {
        flush_pending_volume(proto, now_ms);
    }

    proto->vol_pending           = true;
    proto->vol_pending_is_device = is_device;
    proto->vol_pending_handle    = handle;
    proto->vol_pending_value     = clamped;

    if ((now_ms - proto->last_vol_tx_ms) >= VSO_CLIENT_VOL_COALESCE_MS)
    {
        flush_pending_volume(proto, now_ms);
    }
}

bool vso_client_proto_send_mute(
    vso_client_proto_t *proto,
    bool                is_device,
    uint16_t            handle,
    bool                is_muted)
{
    if (proto == NULL || handle == VSO_INVALID_HANDLE)
    {
        return false;
    }

    /* Apply optimistically. */
    if (proto->state != NULL)
    {
        if (is_device)
        {
            vso_client_device_t *dev = vso_client_state_find_device(proto->state, handle);
            if (dev != NULL)
            {
                dev->is_muted = is_muted ? 1u : 0u;
                proto->state->revision++;
            }
        }
        else
        {
            vso_client_session_t *sess = vso_client_state_find_session(proto->state, handle);
            if (sess != NULL)
            {
                sess->is_muted = is_muted ? 1u : 0u;
                proto->state->revision++;
            }
        }
    }

    if (proto->link_state != VSO_LINK_READY)
    {
        return false;
    }

    vso_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msg_type      = is_device
                                   ? (uint8_t)VSO_MSG_SET_DEVICE_MUTE
                                   : (uint8_t)VSO_MSG_SET_SESSION_MUTE;
    msg.header.flags         = VSO_FLAG_ACK_REQUESTED;
    msg.body.set_mute.handle   = handle;
    msg.body.set_mute.is_muted = is_muted ? 1u : 0u;
    return send_message(proto, &msg);
}

bool vso_client_proto_send_peak_period(vso_client_proto_t *proto, uint16_t period_ms)
{
    if (proto == NULL)
    {
        return false;
    }

    proto->requested_peak_period_ms   = period_ms;
    proto->diag.active_peak_period_ms = period_ms;

    if (proto->link_state != VSO_LINK_READY)
    {
        return false;
    }

    vso_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msg_type               = (uint8_t)VSO_MSG_SET_PEAK_PERIOD;
    msg.header.flags                  = VSO_FLAG_ACK_REQUESTED;
    msg.body.set_peak_period.period_ms = period_ms;
    return send_message(proto, &msg);
}

bool vso_client_proto_send_snapshot_request(vso_client_proto_t *proto)
{
    if (proto == NULL || proto->link_state != VSO_LINK_READY)
    {
        return false;
    }

    vso_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msg_type = (uint8_t)VSO_MSG_REQUEST_SNAPSHOT;
    msg.header.flags    = VSO_FLAG_NONE;
    return send_message(proto, &msg);
}

bool vso_client_proto_send_ping(vso_client_proto_t *proto, uint32_t now_ms)
{
    if (proto == NULL)
    {
        return false;
    }

    vso_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.header.msg_type              = (uint8_t)VSO_MSG_PING;
    msg.header.flags                 = VSO_FLAG_NONE;
    msg.body.ping_pong.timestamp_ms  = now_ms;
    proto->last_ping_tx_ms           = now_ms;
    return send_message(proto, &msg);
}

void vso_client_proto_get_diag(const vso_client_proto_t *proto, vso_client_diag_t *out_diag)
{
    if (proto == NULL || out_diag == NULL)
    {
        return;
    }
    *out_diag                    = proto->diag;
    out_diag->link_state         = proto->link_state;
    out_diag->rx_frames          = proto->decoder.frames_ok;
    out_diag->rx_crc_errors      = proto->decoder.crc_errors;
    out_diag->rx_cobs_errors     = proto->decoder.cobs_errors;
    out_diag->rx_length_errors   = proto->decoder.length_errors;
    out_diag->rx_overflow_errors = proto->decoder.overflow_errors;
}
