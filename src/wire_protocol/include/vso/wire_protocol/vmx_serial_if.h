/**
 * @file vmx_serial_if.h
 * @brief Public C11 wire ABI, enumerations, fixed-point helpers, and message
 *        structures for the VMX Serial Observer binary protocol.
 *
 * Shared verbatim between the C++20 host applications (`server/main.cpp`,
 * `server_test_client/main.cpp`) and the bare-metal STM32F4 firmware
 * (`client/main.c`), requiring zero dynamic allocation.
 *
 * @defgroup vso_wire_protocol Wire Protocol (C11)
 * @brief COBS-framed, CRC-16-verified, little-endian serial protocol for VMX
 *        audio state.
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Current wire protocol version. */
#define VSO_PROTOCOL_VERSION ((uint8_t)1U)

/** @brief COBS frame terminator byte on the wire. */
#define VSO_FRAME_DELIMITER ((uint8_t)0x00U)

/** @brief Reserved sentinel handle (never assigned). */
#define VSO_INVALID_HANDLE ((uint16_t)0U)

/** @brief Maximum UTF-8 name byte length (excluding NUL). */
#define VSO_MAX_NAME_LEN ((size_t)64U)

/** @brief Serialized header size in bytes. */
#define VSO_HEADER_SIZE ((size_t)6U)

/** @brief Appended CRC-16/CCITT-FALSE trailer size in bytes. */
#define VSO_CRC_SIZE ((size_t)2U)

/** @brief Maximum message payload size in bytes. */
#define VSO_MAX_PAYLOAD_SIZE ((size_t)256U)

/** @brief Max pre-COBS packet + CRC size in bytes. */
#define VSO_MAX_RAW_PACKET_SIZE                                                \
    (VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE + VSO_CRC_SIZE)

/**
 * @brief Maximum encoded wire frame size in bytes, including trailing 0x00
 *        delimiter.
 */
#define VSO_MAX_ENCODED_FRAME_SIZE                                             \
    (VSO_COBS_MAX_ENCODED_SIZE(VSO_MAX_RAW_PACKET_SIZE) + 1U)

/**
 * @brief Maximum entries in a single PEAK_BATCH payload
 *        (1 count + 50 * 5 bytes <= 256).
 */
#define VSO_MAX_PEAK_BATCH_ENTRIES ((size_t)50U)

/** @brief Fractional bit count for UQ1.15. */
#define VSO_UQ1_15_FRAC_BITS (15U)

/** @brief Fixed-point representation of 0.0. */
#define VSO_UQ1_15_ZERO ((vsoUq115_t)0x0000U)

/** @brief Fixed-point representation of 1.0 (32768). */
#define VSO_UQ1_15_ONE ((vsoUq115_t)0x8000U)

/** @name Header Flag Bits
 * @{ */
/** @brief No header flags set. */
#define VSO_FLAG_NONE ((uint8_t)0x00U)
/** @brief Sender expects an explicit ACK/NACK reply. */
#define VSO_FLAG_ACK_REQUESTED ((uint8_t)(1U << 0U))
/** @} */

/** @name Device Update Field Mask Bits
 * Bitmask values for `vsoDeviceUpdated_t::fieldMask`.
 * @{ */
#define VSO_DEV_FIELD_NAME    ((uint8_t)(1U << 0U))
#define VSO_DEV_FIELD_STATE   ((uint8_t)(1U << 1U))
#define VSO_DEV_FIELD_DEFAULT ((uint8_t)(1U << 2U))
#define VSO_DEV_FIELD_VOLUME  ((uint8_t)(1U << 3U))
#define VSO_DEV_FIELD_MUTE    ((uint8_t)(1U << 4U))
/** @brief Union of all valid device update bits. */
#define VSO_DEV_FIELD_ALL_VALID ((uint8_t)0x1FU)
/** @} */

/** @name Session Update Field Mask Bits
 * Bitmask values for `vsoSessionUpdated_t::fieldMask`.
 * @{ */
#define VSO_SESS_FIELD_NAME               ((uint8_t)(1U << 0U))
#define VSO_SESS_FIELD_STATE              ((uint8_t)(1U << 1U))
#define VSO_SESS_FIELD_CONTROL_CAPABILITY ((uint8_t)(1U << 2U))
#define VSO_SESS_FIELD_VOLUME             ((uint8_t)(1U << 3U))
#define VSO_SESS_FIELD_MUTE               ((uint8_t)(1U << 4U))
/** @brief Union of all valid session update bits. */
#define VSO_SESS_FIELD_ALL_VALID ((uint8_t)0x1FU)
/** @} */

/* ==== Macros ============================================================== */

/**
 * @brief Worst-case COBS encoded size for @p n raw bytes (excluding trailing
 *        delimiter).
 */
#define VSO_COBS_MAX_ENCODED_SIZE(n) ((size_t)(n) + ((size_t)(n) / 254U) + 1U)

/* ==== Types =============================================================== */

/**
 * @brief Unsigned Q1.15 fixed-point scalar for normalized audio levels in
 *        [0.0, 1.0].
 *
 * Encodes 0.0 as `0x0000` and 1.0 as `0x8000` (32768), giving exact endpoints
 * and ~0.003% resolution with shift-friendly integer arithmetic on
 * microcontrollers.
 */
typedef uint16_t vsoUq115_t;

/** @brief Wire message type identifiers partitioned by direction and role. */
typedef enum vsoMsgType
{
    /* Link & Session Control (0x01 - 0x0F) */
    /** @brief Client -> Server: initiate handshake / resync. */
    VSO_MSG_CLIENT_HELLO = 0x01U,
    /** @brief Server -> Client: confirm session epoch & peak period. */
    VSO_MSG_SERVER_HELLO = 0x02U,
    /** @brief Bidirectional heartbeat probe carrying sender timestamp. */
    VSO_MSG_PING = 0x03U,
    /** @brief Heartbeat reply echoing the PING timestamp. */
    VSO_MSG_PONG = 0x04U,
    /** @brief Client -> Server: request an atomic full state snapshot. */
    VSO_MSG_REQUEST_SNAPSHOT = 0x05U,
    /** @brief Server -> Client: opens a full device/session snapshot. */
    VSO_MSG_SNAPSHOT_BEGIN = 0x06U,
    /** @brief Server -> Client: closes a full device/session snapshot. */
    VSO_MSG_SNAPSHOT_END = 0x07U,
    /** @brief Command accepted and applied. */
    VSO_MSG_ACK = 0x08U,
    /** @brief Command rejected; see `vsoAck_t::status`. */
    VSO_MSG_NACK = 0x09U,
    /** @brief Server -> Client: orderly host shutdown (0-byte payload). */
    VSO_MSG_SERVER_GOODBYE = 0x0AU,

    /* Server -> Client VMX State Notifications (0x10 - 0x2F) */
    /** @brief Audio endpoint discovered or enumerated in snapshot. */
    VSO_MSG_DEVICE_ADDED = 0x10U,
    /** @brief Audio endpoint removed from mixer. */
    VSO_MSG_DEVICE_REMOVED = 0x11U,
    /**
     * @brief Incremental device property delta
     *        (masked by `vsoDeviceUpdated_t::fieldMask`).
     */
    VSO_MSG_DEVICE_UPDATED = 0x12U,
    /** @brief Audio session discovered or enumerated in snapshot. */
    VSO_MSG_SESSION_ADDED = 0x20U,
    /** @brief Audio session expired or removed. */
    VSO_MSG_SESSION_REMOVED = 0x21U,
    /**
     * @brief Incremental session property delta
     *        (masked by `vsoSessionUpdated_t::fieldMask`).
     */
    VSO_MSG_SESSION_UPDATED = 0x22U,
    /** @brief Packed batch of live device/session peak meter samples. */
    VSO_MSG_PEAK_BATCH = 0x28U,

    /* Client -> Server Commands (0x30 - 0x3F) */
    /** @brief Set target audio device volume (`vsoUq115_t`). */
    VSO_MSG_SET_DEVICE_VOLUME = 0x30U,
    /** @brief Set target audio device mute state. */
    VSO_MSG_SET_DEVICE_MUTE = 0x31U,
    /** @brief Set target audio session volume (`vsoUq115_t`). */
    VSO_MSG_SET_SESSION_VOLUME = 0x32U,
    /** @brief Set target audio session mute state. */
    VSO_MSG_SET_SESSION_MUTE = 0x33U,
    /** @brief Update peak sampling interval in ms (0 disables). */
    VSO_MSG_SET_PEAK_PERIOD = 0x34U,
} vsoMsgType_t;

/** @brief Protocol codec and command execution status codes. */
typedef enum vsoStatus
{
    /** @brief Operation succeeded. */
    VSO_STATUS_OK = 0U,
    /** @brief Unrecognized `vsoMsgType_t` value. */
    VSO_STATUS_ERR_UNKNOWN_MSG = 1U,
    /** @brief Malformed, out-of-range, or truncated payload. */
    VSO_STATUS_ERR_BAD_PAYLOAD = 2U,
    /** @brief Referenced device or session handle does not exist. */
    VSO_STATUS_ERR_NOT_FOUND = 3U,
    /** @brief Target does not support the requested control operation. */
    VSO_STATUS_ERR_UNSUPPORTED = 4U,
    /** @brief OS audio backend rejected or failed the operation. */
    VSO_STATUS_ERR_BACKEND_FAILED = 5U,
    /** @brief Message not permitted in the current session state. */
    VSO_STATUS_ERR_INVALID_STATE = 6U,
    /** @brief Unsupported protocol version in packet header. */
    VSO_STATUS_ERR_VERSION_MISMATCH = 7U,
} vsoStatus_t;

/**
 * @brief Wire representation of
 *        [`vmx::AudioDevice::State`](https://kohsh.github.io/vmx/classvmx_1_1AudioDevice.html).
 */
typedef enum vsoDeviceState
{
    VSO_DEVICE_STATE_UNKNOWN     = 0U,
    VSO_DEVICE_STATE_ACTIVE      = 1U,
    VSO_DEVICE_STATE_DISABLED    = 2U,
    VSO_DEVICE_STATE_NOT_PRESENT = 3U,
    VSO_DEVICE_STATE_UNPLUGGED   = 4U,
} vsoDeviceState_t;

/**
 * @brief Wire representation of
 *        [`vmx::AudioSession::State`](https://kohsh.github.io/vmx/classvmx_1_1AudioSession.html).
 */
typedef enum vsoSessionState
{
    VSO_SESSION_STATE_UNKNOWN  = 0U,
    VSO_SESSION_STATE_ACTIVE   = 1U,
    VSO_SESSION_STATE_INACTIVE = 2U,
    VSO_SESSION_STATE_EXPIRED  = 3U,
} vsoSessionState_t;

/**
 * @brief Wire representation of
 *        [`vmx::AudioSession::ControlCapability`](https://kohsh.github.io/vmx/classvmx_1_1AudioSession.html).
 */
typedef enum vsoControlCapability
{
    /** @brief Read-only / control unavailable on this OS or session. */
    VSO_CONTROL_UNSUPPORTED = 0U,
    /** @brief Waiting for OS authorization (e.g. macOS audio capture TCC). */
    VSO_CONTROL_PENDING_AUTH = 1U,
    /** @brief Volume and mute control supported. */
    VSO_CONTROL_FULL = 2U,
} vsoControlCapability_t;

/** @brief Discriminator for entries inside `vsoPeakBatch_t`. */
typedef enum vsoPeakTargetKind
{
    /** @brief Handle refers to an audio device. */
    VSO_PEAK_TARGET_DEVICE = 0U,
    /** @brief Handle refers to an audio session. */
    VSO_PEAK_TARGET_SESSION = 1U,
} vsoPeakTargetKind_t;

/**
 * @brief Fixed 6-byte packet header preceding every message payload on the
 *        wire.
 */
typedef struct vsoHeader
{
    /** @brief Protocol version (`VSO_PROTOCOL_VERSION`). */
    uint8_t version;
    /** @brief Message discriminator (`vsoMsgType_t`). */
    uint8_t msgType;
    /** @brief Bitmask of `VSO_FLAG_NONE` / `VSO_FLAG_ACK_REQUESTED`. */
    uint8_t flags;
    /** @brief Sender-monotonic sequence number for correlating ACK/NACK. */
    uint8_t seq;
    /** @brief Byte length of the serialized payload following the header. */
    uint16_t payloadLen;
} vsoHeader_t;

/** @brief Payload for `VSO_MSG_CLIENT_HELLO`. */
typedef struct vsoClientHello
{
    /** @brief Client's maximum supported encoded wire frame size. */
    uint16_t maxFrameSize;
    /**
     * @brief Desired peak sampling interval in ms (0 = keep server default).
     */
    uint16_t requestedPeakPeriodMs;
    /** @brief Reserved capability bitmask (currently 0). */
    uint32_t capabilities;
} vsoClientHello_t;

/** @brief Payload for `VSO_MSG_SERVER_HELLO`. */
typedef struct vsoServerHello
{
    /** @brief Server's maximum supported encoded wire frame size. */
    uint16_t maxFrameSize;
    /** @brief Active peak sampling period applied for this session. */
    uint16_t activePeakPeriodMs;
    /** @brief Monotonic server session counter incremented on handshake. */
    uint32_t sessionEpoch;
    /** @brief Reserved capability bitmask (currently 0). */
    uint32_t capabilities;
} vsoServerHello_t;

/** @brief Payload for `VSO_MSG_PING` and `VSO_MSG_PONG`. */
typedef struct vsoPingPong
{
    /** @brief Sender-local millisecond timestamp echoed verbatim in PONG. */
    uint32_t timestampMs;
} vsoPingPong_t;

/** @brief Payload for `VSO_MSG_SNAPSHOT_BEGIN`. */
typedef struct vsoSnapshotBegin
{
    /** @brief Monotonic snapshot ID matched by `VSO_MSG_SNAPSHOT_END`. */
    uint32_t snapshotId;
    /** @brief Number of `VSO_MSG_DEVICE_ADDED` frames to follow. */
    uint16_t deviceCount;
    /** @brief Number of `VSO_MSG_SESSION_ADDED` frames to follow. */
    uint16_t sessionCount;
} vsoSnapshotBegin_t;

/** @brief Payload for `VSO_MSG_SNAPSHOT_END`. */
typedef struct vsoSnapshotEnd
{
    /** @brief Matches the opening `vsoSnapshotBegin_t::snapshotId`. */
    uint32_t snapshotId;
} vsoSnapshotEnd_t;

/** @brief Payload for `VSO_MSG_ACK` and `VSO_MSG_NACK`. */
typedef struct vsoAck
{
    /** @brief Sequence number of the command being acknowledged. */
    uint8_t refSeq;
    /** @brief Message type of the command being acknowledged. */
    uint8_t refMsgType;
    /** @brief Execution outcome (`vsoStatus_t`). */
    uint8_t status;
} vsoAck_t;

/** @brief Payload for `VSO_MSG_DEVICE_ADDED`. */
typedef struct vsoDeviceAdded
{
    /** @brief Server-assigned compact device handle. */
    uint16_t deviceHandle;
    /** @brief `vsoDeviceState_t`. */
    uint8_t state;
    /** @brief Non-zero if this is the OS default output device. */
    uint8_t bIsDefault;
    /** @brief Master volume in UQ1.15. */
    vsoUq115_t volume;
    /** @brief Non-zero if muted. */
    uint8_t bIsMuted;
    /** @brief Valid UTF-8 byte length in `vsoDeviceAdded_t::name`. */
    uint8_t nameLen;
    /** @brief NUL-terminated UTF-8 display name. */
    char name[VSO_MAX_NAME_LEN + 1U];
} vsoDeviceAdded_t;

/** @brief Payload for `VSO_MSG_DEVICE_REMOVED`. */
typedef struct vsoDeviceRemoved
{
    /** @brief Handle of the removed audio device. */
    uint16_t deviceHandle;
} vsoDeviceRemoved_t;

/**
 * @brief Payload for `VSO_MSG_DEVICE_UPDATED`.
 *
 * Only members whose corresponding bit is set in
 * `vsoDeviceUpdated_t::fieldMask` are serialized on the wire and valid after
 * decoding.
 */
typedef struct vsoDeviceUpdated
{
    /** @brief Target audio device handle. */
    uint16_t deviceHandle;
    /**
     * @brief Non-zero subset of `VSO_DEV_FIELD_ALL_VALID`
     *        (`VSO_DEV_FIELD_NAME` .. `VSO_DEV_FIELD_MUTE`).
     */
    uint8_t fieldMask;
    /** @brief Valid when `VSO_DEV_FIELD_STATE` is set. */
    uint8_t state;
    /** @brief Valid when `VSO_DEV_FIELD_DEFAULT` is set. */
    uint8_t bIsDefault;
    /** @brief Valid when `VSO_DEV_FIELD_VOLUME` is set. */
    vsoUq115_t volume;
    /** @brief Valid when `VSO_DEV_FIELD_MUTE` is set. */
    uint8_t bIsMuted;
    /** @brief Valid when `VSO_DEV_FIELD_NAME` is set. */
    uint8_t nameLen;
    /** @brief Valid when `VSO_DEV_FIELD_NAME` is set. */
    char name[VSO_MAX_NAME_LEN + 1U];
} vsoDeviceUpdated_t;

/** @brief Payload for `VSO_MSG_SESSION_ADDED`. */
typedef struct vsoSessionAdded
{
    /** @brief Server-assigned compact session handle. */
    uint16_t sessionHandle;
    /** @brief Handle of the parent audio device. */
    uint16_t deviceHandle;
    /** @brief Owning OS process ID (0 if unavailable). */
    uint32_t processId;
    /** @brief `vsoSessionState_t`. */
    uint8_t state;
    /** @brief `vsoControlCapability_t`. */
    uint8_t controlCapability;
    /** @brief Non-zero for the OS system-sounds session. */
    uint8_t bIsSystemSounds;
    /** @brief Session volume in UQ1.15. */
    vsoUq115_t volume;
    /** @brief Non-zero if muted. */
    uint8_t bIsMuted;
    /** @brief Valid UTF-8 byte length in `vsoSessionAdded_t::name`. */
    uint8_t nameLen;
    /** @brief NUL-terminated UTF-8 display name. */
    char name[VSO_MAX_NAME_LEN + 1U];
} vsoSessionAdded_t;

/** @brief Payload for `VSO_MSG_SESSION_REMOVED`. */
typedef struct vsoSessionRemoved
{
    /** @brief Handle of the removed audio session. */
    uint16_t sessionHandle;
} vsoSessionRemoved_t;

/**
 * @brief Payload for `VSO_MSG_SESSION_UPDATED`.
 *
 * Only members whose corresponding bit is set in
 * `vsoSessionUpdated_t::fieldMask` are serialized on the wire and valid after
 * decoding.
 */
typedef struct vsoSessionUpdated
{
    /** @brief Target audio session handle. */
    uint16_t sessionHandle;
    /**
     * @brief Non-zero subset of `VSO_SESS_FIELD_ALL_VALID`
     *        (`VSO_SESS_FIELD_NAME` .. `VSO_SESS_FIELD_MUTE`).
     */
    uint8_t fieldMask;
    /** @brief Valid when `VSO_SESS_FIELD_STATE` is set. */
    uint8_t state;
    /** @brief Valid when `VSO_SESS_FIELD_CONTROL_CAPABILITY` is set. */
    uint8_t controlCapability;
    /** @brief Valid when `VSO_SESS_FIELD_VOLUME` is set. */
    vsoUq115_t volume;
    /** @brief Valid when `VSO_SESS_FIELD_MUTE` is set. */
    uint8_t bIsMuted;
    /** @brief Valid when `VSO_SESS_FIELD_NAME` is set. */
    uint8_t nameLen;
    /** @brief Valid when `VSO_SESS_FIELD_NAME` is set. */
    char name[VSO_MAX_NAME_LEN + 1U];
} vsoSessionUpdated_t;

/**
 * @brief Single device or session peak meter sample inside `vsoPeakBatch_t`.
 */
typedef struct vsoPeakEntry
{
    /** @brief `vsoPeakTargetKind_t` (device vs. session). */
    uint8_t kind;
    /** @brief Target device or session handle. */
    uint16_t handle;
    /** @brief Instantaneous peak level in UQ1.15. */
    vsoUq115_t peak;
} vsoPeakEntry_t;

/** @brief Payload for `VSO_MSG_PEAK_BATCH`. */
typedef struct vsoPeakBatch
{
    /** @brief Number of valid entries in `vsoPeakBatch_t::entries`. */
    uint8_t count;
    /** @brief Packed peak samples. */
    vsoPeakEntry_t entries[VSO_MAX_PEAK_BATCH_ENTRIES];
} vsoPeakBatch_t;

/**
 * @brief Payload for `VSO_MSG_SET_DEVICE_VOLUME` and
 *        `VSO_MSG_SET_SESSION_VOLUME`.
 */
typedef struct vsoSetVolume
{
    /** @brief Target device or session handle. */
    uint16_t handle;
    /** @brief Requested volume in UQ1.15. */
    vsoUq115_t volume;
} vsoSetVolume_t;

/**
 * @brief Payload for `VSO_MSG_SET_DEVICE_MUTE` and `VSO_MSG_SET_SESSION_MUTE`.
 */
typedef struct vsoSetMute
{
    /** @brief Target device or session handle. */
    uint16_t handle;
    /** @brief Non-zero to mute, 0 to unmute. */
    uint8_t bIsMuted;
} vsoSetMute_t;

/** @brief Payload for `VSO_MSG_SET_PEAK_PERIOD`. */
typedef struct vsoSetPeakPeriod
{
    /**
     * @brief Requested peak sampling period in ms (0 disables peak updates).
     */
    uint16_t periodMs;
} vsoSetPeakPeriod_t;

/**
 * @brief Tagged union representing any decoded or outbound VSO protocol
 *        message.
 *
 * The active member of `vsoMessage_t::body` is selected by
 * `vsoHeader_t::msgType`.
 */
typedef struct vsoMessage
{
    /**
     * @brief Packet header; `vsoHeader_t::msgType` selects the active union
     *        arm.
     */
    vsoHeader_t header;
    union
    {
        vsoClientHello_t    clientHello;
        vsoServerHello_t    serverHello;
        vsoPingPong_t       pingPong;
        vsoSnapshotBegin_t  snapshotBegin;
        vsoSnapshotEnd_t    snapshotEnd;
        vsoAck_t            ack;
        vsoDeviceAdded_t    deviceAdded;
        vsoDeviceRemoved_t  deviceRemoved;
        vsoDeviceUpdated_t  deviceUpdated;
        vsoSessionAdded_t   sessionAdded;
        vsoSessionRemoved_t sessionRemoved;
        vsoSessionUpdated_t sessionUpdated;
        vsoPeakBatch_t      peakBatch;
        vsoSetVolume_t      setVolume;
        vsoSetMute_t        setMute;
        vsoSetPeakPeriod_t  setPeakPeriod;
    } body;
} vsoMessage_t;

/* ==== Public Function Implementations ===================================== */

/**
 * @brief Clamps a raw UQ1.15 value to the valid range
 *        [VSO_UQ1_15_ZERO, VSO_UQ1_15_ONE].
 * @param value Raw UQ1.15 value.
 * @return Clamped value in [0x0000, 0x8000].
 */
static inline vsoUq115_t
vsoUq115Clamp(
    vsoUq115_t value
)
{
    return (value > VSO_UQ1_15_ONE) ? VSO_UQ1_15_ONE : value;
}

/**
 * @brief Converts a normalized float in [0.0F, 1.0F] to UQ1.15 with
 *        round-to-nearest.
 *
 * NaN and negative inputs clamp to `VSO_UQ1_15_ZERO`; values >= 1.0F clamp to
 * `VSO_UQ1_15_ONE`.
 *
 * @param value Normalized volume or peak level.
 * @return Clamped UQ1.15 fixed-point representation.
 */
static inline vsoUq115_t
vsoUq115FromFloat(
    float value
)
{
    /* Reject NaN and negative values. */
    if (!(value > 0.0F))
    {
        return VSO_UQ1_15_ZERO;
    }
    if (value >= 1.0F)
    {
        return VSO_UQ1_15_ONE;
    }

    uint32_t scaled = (uint32_t)((value * (float)VSO_UQ1_15_ONE) + 0.5F);
    if (scaled > (uint32_t)VSO_UQ1_15_ONE)
    {
        return VSO_UQ1_15_ONE;
    }
    return (vsoUq115_t)scaled;
}

/**
 * @brief Converts a UQ1.15 fixed-point level to a normalized float in
 *        [0.0F, 1.0F].
 * @param value UQ1.15 level (values above `VSO_UQ1_15_ONE` are clamped to
 *              1.0F).
 * @return Normalized floating-point level.
 */
static inline float
vsoUq115ToFloat(
    vsoUq115_t value
)
{
    vsoUq115_t clamped = vsoUq115Clamp(value);
    return (float)clamped / (float)VSO_UQ1_15_ONE;
}

/** @} */ /* end of vso_wire_protocol */

#ifdef __cplusplus
}
#endif
