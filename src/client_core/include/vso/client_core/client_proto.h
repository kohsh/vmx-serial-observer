/**
 * @file client_proto.h
 * @brief Embedded client protocol session state machine, heartbeat, and volume coalescer.
 *
 * @defgroup vso_client_proto Client Protocol Engine
 * @ingroup vso_client_core
 * @brief Streaming COBS/CRC-16 frame client, handshake/reconnect FSM, keepalive PING/PONG
 *        RTT tracking, optimistic local echo, and 40 ms volume command coalescing.
 * @{
 */
#pragma once

#include <vso/client_core/client_state.h>
#include <vso/wire_protocol/frame.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Client protocol link synchronization phase. */
typedef enum vso_client_link_state
{
    VSO_LINK_DISCONNECTED = 0u, /**< No live host; retrying CLIENT_HELLO periodically. */
    VSO_LINK_HANDSHAKING  = 1u, /**< CLIENT_HELLO sent; awaiting SERVER_HELLO. */
    VSO_LINK_SYNCING      = 2u, /**< SERVER_HELLO received; receiving initial snapshot. */
    VSO_LINK_READY        = 3u  /**< Fully synced with live host mixer. */
} vso_client_link_state_t;

/** @brief Wire frame transmit callback invoked by `vso_client_proto_t`. */
typedef bool (*vso_client_tx_fn)(
    const uint8_t *frame,
    size_t         frame_len,
    void          *user_data);

/** @brief Protocol & RTOS telemetry snapshot displayed in Diagnostics mode. */
typedef struct vso_client_diag
{
    vso_client_link_state_t link_state;
    uint32_t                session_epoch;
    uint16_t                active_peak_period_ms;
    uint32_t                last_rtt_ms;
    uint32_t                rx_frames;
    uint32_t                tx_frames;
    uint32_t                rx_crc_errors;
    uint32_t                rx_cobs_errors;
    uint32_t                rx_length_errors;
    uint32_t                rx_overflow_errors;
    uint32_t                rx_decode_errors;
    uint32_t                acks_ok;
    uint32_t                nacks;
    uint32_t                reconnects;

    /* Populated by embedded RTOS runtime (0 / NULL when running in host tests). */
    uint32_t                rtos_free_heap_bytes;
    uint32_t                rtos_min_heap_bytes;
    uint16_t                rtos_proto_stack_hwm;
    uint16_t                rtos_input_stack_hwm;
    uint16_t                rtos_display_stack_hwm;
    const char             *board_name;
} vso_client_diag_t;

/** @brief Tuning constants for handshake, heartbeat, and volume rate limiting. */
#define VSO_CLIENT_HELLO_RETRY_MS        (500u)
#define VSO_CLIENT_PING_INTERVAL_MS      (500u)
#define VSO_CLIENT_LINK_TIMEOUT_MS       (1800u)
#define VSO_CLIENT_VOL_COALESCE_MS       (40u)   /**< Max ~25 Hz volume TX rate. */
#define VSO_CLIENT_DEFAULT_PEAK_MS       (50u)   /**< Default 20 Hz peak stream. */

/** @brief Embedded client protocol session engine (zero dynamic allocation). */
typedef struct vso_client_proto
{
    vso_frame_decoder_t     decoder;
    vso_client_state_t     *state;
    vso_client_tx_fn        tx_fn;
    void                   *tx_user_data;

    vso_client_link_state_t link_state;
    uint8_t                 tx_seq;
    uint16_t                requested_peak_period_ms;

    uint32_t                last_hello_tx_ms;
    uint32_t                last_ping_tx_ms;
    uint32_t                last_rx_ms;
    bool                    rx_seen;

    /* Coalesced pending volume command to avoid flooding UART on fast spins. */
    bool                    vol_pending;
    bool                    vol_pending_is_device;
    uint16_t                vol_pending_handle;
    vso_uq1_15_t            vol_pending_value;
    uint32_t                last_vol_tx_ms;

    /* Scratch TX buffer (avoids large stack frames in RTOS tasks). */
    uint8_t                 tx_frame_buf[VSO_MAX_ENCODED_FRAME_SIZE];

    vso_client_diag_t       diag;
    bool                    state_dirty;
} vso_client_proto_t;

/**
 * @brief Initializes a client protocol session attached to @p state and @p tx_fn.
 */
void vso_client_proto_init(
    vso_client_proto_t *proto,
    vso_client_state_t *state,
    vso_client_tx_fn    tx_fn,
    void               *tx_user_data);

/**
 * @brief Feeds raw received serial bytes into the streaming decoder and updates state.
 * @return true if link state or audio mirror changed.
 */
bool vso_client_proto_feed_bytes(
    vso_client_proto_t *proto,
    const uint8_t      *data,
    size_t              len,
    uint32_t            now_ms);

/**
 * @brief Drives periodic handshake retries, keepalive PINGs, timeouts, and volume flush.
 * @return true if link state changed.
 */
bool vso_client_proto_tick(vso_client_proto_t *proto, uint32_t now_ms);

/**
 * @brief Immediately marks the session disconnected (e.g. on USB DTR drop or host goodbye).
 *
 * Clears the local audio mirror, resets the streaming decoder, increments reconnect count
 * when transitioning out of an active session, and primes the next `CLIENT_HELLO`.
 *
 * @return true if the link state transitioned to `VSO_LINK_DISCONNECTED`.
 */
bool vso_client_proto_notify_link_down(vso_client_proto_t *proto, uint32_t now_ms);

/**
 * @brief Immediately transmits a `CLIENT_HELLO` if currently disconnected or handshaking
 *        (e.g. right when USB DTR transitions HIGH after host port open).
 * @return true if a hello frame was transmitted or link state changed.
 */
bool vso_client_proto_request_hello_now(vso_client_proto_t *proto, uint32_t now_ms);

/**
 * @brief Queues a coalesced volume update and applies it optimistically to local state.
 */
void vso_client_proto_request_volume(
    vso_client_proto_t *proto,
    bool                is_device,
    uint16_t            handle,
    vso_uq1_15_t        volume,
    uint32_t            now_ms);

/**
 * @brief Sends an immediate mute command and applies it optimistically to local state.
 */
bool vso_client_proto_send_mute(
    vso_client_proto_t *proto,
    bool                is_device,
    uint16_t            handle,
    bool                is_muted);

/** @brief Sends `VSO_MSG_SET_PEAK_PERIOD` (0 disables peak streaming). */
bool vso_client_proto_send_peak_period(vso_client_proto_t *proto, uint16_t period_ms);

/** @brief Sends `VSO_MSG_REQUEST_SNAPSHOT` to force a full host resync. */
bool vso_client_proto_send_snapshot_request(vso_client_proto_t *proto);

/** @brief Sends an explicit `VSO_MSG_PING` stamped with @p now_ms. */
bool vso_client_proto_send_ping(vso_client_proto_t *proto, uint32_t now_ms);

/** @brief Refreshes decoder error counters in `proto->diag` and copies it to @p out_diag. */
void vso_client_proto_get_diag(const vso_client_proto_t *proto, vso_client_diag_t *out_diag);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_proto */
