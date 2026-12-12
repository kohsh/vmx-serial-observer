/**
 * @file client_proto.h
 * @brief Embedded client protocol session state machine, heartbeat, and volume
 *        coalescer.
 *
 * @defgroup vmxdeck_client_proto Client Protocol Engine
 * @ingroup vmxdeck_client_core
 * @brief Streaming COBS/CRC-16 frame client, handshake/reconnect FSM, keepalive
 *        PING/PONG RTT tracking, optimistic local echo, and 40 ms volume
 *        command coalescing.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vmxdeck/client_core/client_state.h>
#include <vmxdeck/wire_protocol/frame.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @name Protocol Timing Constants
 * Tuning constants for handshake, heartbeat, and volume rate limiting.
 * @{
 */
#define VMXDECK_CLIENT_HELLO_RETRY_MS   (500U)
#define VMXDECK_CLIENT_PING_INTERVAL_MS (500U)
#define VMXDECK_CLIENT_LINK_TIMEOUT_MS  (1800U)
/** @brief Max ~25 Hz volume TX rate. */
#define VMXDECK_CLIENT_VOL_COALESCE_MS (40U)
/**
 * @brief How long after the last local volume change the host's volume
 *        updates for that target are held off (see vmxDeckClientProto_t::volHold).
 */
#define VMXDECK_CLIENT_VOL_HOLD_MS (500U)
/** @brief Default 20 Hz peak stream. */
#define VMXDECK_CLIENT_DEFAULT_PEAK_MS (50U)
/** @} */

/* ==== Types =============================================================== */

/** @brief Client protocol link synchronization phase. */
typedef enum vmxDeckClientLinkState
{
    /** @brief No live host; retrying CLIENT_HELLO periodically. */
    VMXDECK_LINK_DISCONNECTED = 0U,
    /** @brief CLIENT_HELLO sent; awaiting SERVER_HELLO. */
    VMXDECK_LINK_HANDSHAKING = 1U,
    /** @brief SERVER_HELLO received; receiving initial snapshot. */
    VMXDECK_LINK_SYNCING = 2U,
    /** @brief Fully synced with live host mixer. */
    VMXDECK_LINK_READY = 3U,
} vmxDeckClientLinkState_t;

/** @brief Wire frame transmit callback invoked by `vmxDeckClientProto_t`. */
typedef bool (*vmxDeckClientTxFn_t)(
    const uint8_t *pFrame,
    size_t         frameLen,
    void          *pUserData
);

/** @brief Protocol & RTOS telemetry snapshot displayed in Diagnostics mode. */
typedef struct vmxDeckClientDiag
{
    vmxDeckClientLinkState_t linkState;
    uint32_t                 sessionEpoch;
    uint16_t                 activePeakPeriodMs;
    uint32_t                 lastRttMs;
    uint32_t                 rxFrames;
    uint32_t                 txFrames;
    uint32_t                 rxCrcErrors;
    uint32_t                 rxCobsErrors;
    uint32_t                 rxLengthErrors;
    uint32_t                 rxOverflowErrors;
    uint32_t                 rxDecodeErrors;
    uint32_t                 acksOk;
    uint32_t                 nacks;
    uint32_t                 reconnects;

    /*
     * Populated by embedded RTOS runtime (0 / NULL when running in host
     * tests).
     */
    uint32_t    rtosFreeHeapBytes;
    uint32_t    rtosMinHeapBytes;
    uint16_t    rtosProtoStackHwm;
    uint16_t    rtosInputStackHwm;
    uint16_t    rtosDisplayStackHwm;
    const char *pBoardName;
} vmxDeckClientDiag_t;

/** @brief Embedded client protocol session engine (zero dynamic allocation). */
typedef struct vmxDeckClientProto
{
    vmxDeckFrameDecoder_t decoder;
    vmxDeckClientState_t *pState;
    vmxDeckClientTxFn_t   pTxFn;
    void                 *pTxUserData;

    vmxDeckClientLinkState_t linkState;
    uint8_t                  txSeq;
    uint16_t                 requestedPeakPeriodMs;

    uint32_t lastHelloTxMs;
    uint32_t lastPingTxMs;
    uint32_t lastRxMs;
    bool     bRxSeen;

    /*
     * Coalesced pending volume command to avoid flooding UART on fast spins.
     */
    bool           bVolPending;
    bool           bVolPendingIsDevice;
    uint16_t       volPendingHandle;
    vmxDeckUq115_t volPendingValue;
    uint32_t       lastVolTxMs;

    /*
     * While the user is changing a volume, the host's echoes of earlier
     * values lag behind. Holding the local value against them keeps the
     * control from jumping back mid-gesture (and the next encoder detent
     * from building on a stale value). The hold ends when the host echoes
     * the held value, or VMXDECK_CLIENT_VOL_HOLD_MS after the last change; the
     * host's latest value then wins.
     */
    bool           bVolHeld;
    bool           bVolHeldIsDevice;
    uint16_t       volHeldHandle;
    vmxDeckUq115_t volHeldValue;
    uint32_t       volHeldSinceMs;
    bool           bVolHeldHostSeen;
    vmxDeckUq115_t volHeldHostValue;

    /* Scratch TX buffer (avoids large stack frames in RTOS tasks). */
    uint8_t txFrameBuf[VMXDECK_MAX_ENCODED_FRAME_SIZE];

    vmxDeckClientDiag_t diag;
    bool                bStateDirty;
} vmxDeckClientProto_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes a client protocol session attached to @p pState and
 *        @p pTxFn.
 */
void vmxDeckClientProtoInit(
    vmxDeckClientProto_t *pProto,
    vmxDeckClientState_t *pState,
    vmxDeckClientTxFn_t   pTxFn,
    void                 *pTxUserData
);

/**
 * @brief Feeds raw received serial bytes into the streaming decoder and updates
 *        state.
 * @return true if link state or audio mirror changed.
 */
bool vmxDeckClientProtoFeedBytes(
    vmxDeckClientProto_t *pProto,
    const uint8_t        *pData,
    size_t                len,
    uint32_t              nowMs
);

/**
 * @brief Drives periodic handshake retries, keepalive PINGs, timeouts, and
 *        volume flush.
 * @return true if link state changed.
 */
bool vmxDeckClientProtoTick(vmxDeckClientProto_t *pProto, uint32_t nowMs);

/**
 * @brief Immediately marks the session disconnected (e.g. on USB DTR drop or
 *        host goodbye).
 *
 * Clears the local audio mirror, resets the streaming decoder, increments
 * reconnect count when transitioning out of an active session, and primes the
 * next `CLIENT_HELLO`.
 *
 * @return true if the link state transitioned to `VMXDECK_LINK_DISCONNECTED`.
 */
bool
vmxDeckClientProtoNotifyLinkDown(vmxDeckClientProto_t *pProto, uint32_t nowMs);

/**
 * @brief Immediately transmits a `CLIENT_HELLO` if currently disconnected or
 *        handshaking (e.g. right when USB DTR transitions HIGH after host port
 *        open).
 * @return true if a hello frame was transmitted or link state changed.
 */
bool
vmxDeckClientProtoRequestHelloNow(vmxDeckClientProto_t *pProto, uint32_t nowMs);

/**
 * @brief Queues a coalesced volume update and applies it optimistically to
 *        local state.
 */
void vmxDeckClientProtoRequestVolume(
    vmxDeckClientProto_t *pProto,
    bool                  bIsDevice,
    uint16_t              handle,
    vmxDeckUq115_t        volume,
    uint32_t              nowMs
);

/**
 * @brief Sends an immediate mute command and applies it optimistically to local
 *        state.
 */
bool vmxDeckClientProtoSendMute(
    vmxDeckClientProto_t *pProto,
    bool                  bIsDevice,
    uint16_t              handle,
    bool                  bIsMuted
);

/** @brief Sends `VMXDECK_MSG_SET_PEAK_PERIOD` (0 disables peak streaming). */
bool vmxDeckClientProtoSendPeakPeriod(
    vmxDeckClientProto_t *pProto,
    uint16_t              periodMs
);

/** @brief Sends `VMXDECK_MSG_REQUEST_SNAPSHOT` to force a full host resync. */
bool vmxDeckClientProtoSendSnapshotRequest(vmxDeckClientProto_t *pProto);

/** @brief Sends an explicit `VMXDECK_MSG_PING` stamped with @p nowMs. */
bool vmxDeckClientProtoSendPing(vmxDeckClientProto_t *pProto, uint32_t nowMs);

/**
 * @brief Refreshes decoder error counters in `pProto->diag` and copies it to
 *        @p pOutDiag.
 */
void vmxDeckClientProtoGetDiag(
    const vmxDeckClientProto_t *pProto,
    vmxDeckClientDiag_t        *pOutDiag
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_proto */
