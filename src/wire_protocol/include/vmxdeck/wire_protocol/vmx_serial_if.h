/**
 * @file vmx_serial_if.h
 * @brief Public C11 wire ABI, enumerations, fixed-point helpers, and message
 *        structures for the VMX Deck binary protocol.
 *
 * Shared verbatim between the C++20 host applications (`server/main.cpp`,
 * `server_test_client/main.cpp`) and the bare-metal STM32F4 firmware
 * (`client/main.c`), requiring zero dynamic allocation.
 *
 * @defgroup vmxdeck_wire_protocol Wire Protocol (C11)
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
#define VMXDECK_PROTOCOL_VERSION ((uint8_t)1U)

/** @brief COBS frame terminator byte on the wire. */
#define VMXDECK_FRAME_DELIMITER ((uint8_t)0x00U)

/** @brief Reserved sentinel handle (never assigned). */
#define VMXDECK_INVALID_HANDLE ((uint16_t)0U)

/** @brief Maximum UTF-8 name byte length (excluding NUL). */
#define VMXDECK_MAX_NAME_LEN ((size_t)64U)

/** @brief Serialized header size in bytes. */
#define VMXDECK_HEADER_SIZE ((size_t)6U)

/** @brief Appended CRC-16/CCITT-FALSE trailer size in bytes. */
#define VMXDECK_CRC_SIZE ((size_t)2U)

/** @brief Maximum message payload size in bytes. */
#define VMXDECK_MAX_PAYLOAD_SIZE ((size_t)256U)

/** @brief Max pre-COBS packet + CRC size in bytes. */
#define VMXDECK_MAX_RAW_PACKET_SIZE                                            \
    (VMXDECK_HEADER_SIZE + VMXDECK_MAX_PAYLOAD_SIZE + VMXDECK_CRC_SIZE)

/**
 * @brief Maximum encoded wire frame size in bytes, including trailing 0x00
 *        delimiter.
 */
#define VMXDECK_MAX_ENCODED_FRAME_SIZE                                         \
    (VMXDECK_COBS_MAX_ENCODED_SIZE(VMXDECK_MAX_RAW_PACKET_SIZE) + 1U)

/**
 * @brief Maximum entries in a single PEAK_BATCH payload
 *        (1 count + 50 * 5 bytes <= 256).
 */
#define VMXDECK_MAX_PEAK_BATCH_ENTRIES ((size_t)50U)

/** @brief Fractional bit count for UQ1.15. */
#define VMXDECK_UQ1_15_FRAC_BITS (15U)

/** @brief Fixed-point representation of 0.0. */
#define VMXDECK_UQ1_15_ZERO ((vmxDeckUq115_t)0x0000U)

/** @brief Fixed-point representation of 1.0 (32768). */
#define VMXDECK_UQ1_15_ONE ((vmxDeckUq115_t)0x8000U)

/** @name Header Flag Bits
 * @{ */
/** @brief No header flags set. */
#define VMXDECK_FLAG_NONE ((uint8_t)0x00U)
/** @brief Sender expects an explicit ACK/NACK reply. */
#define VMXDECK_FLAG_ACK_REQUESTED ((uint8_t)(1U << 0U))
/** @} */

/** @name Device Update Field Mask Bits
 * Bitmask values for `vmxDeckDeviceUpdated_t::fieldMask`.
 * @{ */
#define VMXDECK_DEV_FIELD_NAME    ((uint8_t)(1U << 0U))
#define VMXDECK_DEV_FIELD_STATE   ((uint8_t)(1U << 1U))
#define VMXDECK_DEV_FIELD_DEFAULT ((uint8_t)(1U << 2U))
#define VMXDECK_DEV_FIELD_VOLUME  ((uint8_t)(1U << 3U))
#define VMXDECK_DEV_FIELD_MUTE    ((uint8_t)(1U << 4U))
/** @brief Union of all valid device update bits. */
#define VMXDECK_DEV_FIELD_ALL_VALID ((uint8_t)0x1FU)
/** @} */

/** @name Session Update Field Mask Bits
 * Bitmask values for `vmxDeckSessionUpdated_t::fieldMask`.
 * @{ */
#define VMXDECK_SESS_FIELD_NAME               ((uint8_t)(1U << 0U))
#define VMXDECK_SESS_FIELD_STATE              ((uint8_t)(1U << 1U))
#define VMXDECK_SESS_FIELD_CONTROL_CAPABILITY ((uint8_t)(1U << 2U))
#define VMXDECK_SESS_FIELD_VOLUME             ((uint8_t)(1U << 3U))
#define VMXDECK_SESS_FIELD_MUTE               ((uint8_t)(1U << 4U))
/** @brief Union of all valid session update bits. */
#define VMXDECK_SESS_FIELD_ALL_VALID ((uint8_t)0x1FU)
/** @} */

/* ==== Macros ============================================================== */

/**
 * @brief Worst-case COBS encoded size for @p n raw bytes (excluding trailing
 *        delimiter).
 */
#define VMXDECK_COBS_MAX_ENCODED_SIZE(n)                                       \
    ((size_t)(n) + ((size_t)(n) / 254U) + 1U)

/* ==== Types =============================================================== */

/**
 * @brief Unsigned Q1.15 fixed-point scalar for normalized audio levels in
 *        [0.0, 1.0].
 *
 * Encodes 0.0 as `0x0000` and 1.0 as `0x8000` (32768), giving exact endpoints
 * and ~0.003% resolution with shift-friendly integer arithmetic on
 * microcontrollers.
 */
typedef uint16_t vmxDeckUq115_t;

/** @brief Wire message type identifiers partitioned by direction and role. */
typedef enum vmxDeckMsgType
{
    /* Link & Session Control (0x01 - 0x0F) */
    /** @brief Client -> Server: initiate handshake / resync. */
    VMXDECK_MSG_CLIENT_HELLO = 0x01U,
    /** @brief Server -> Client: confirm session epoch & peak period. */
    VMXDECK_MSG_SERVER_HELLO = 0x02U,
    /** @brief Bidirectional heartbeat probe carrying sender timestamp. */
    VMXDECK_MSG_PING = 0x03U,
    /** @brief Heartbeat reply echoing the PING timestamp. */
    VMXDECK_MSG_PONG = 0x04U,
    /** @brief Client -> Server: request an atomic full state snapshot. */
    VMXDECK_MSG_REQUEST_SNAPSHOT = 0x05U,
    /** @brief Server -> Client: opens a full device/session snapshot. */
    VMXDECK_MSG_SNAPSHOT_BEGIN = 0x06U,
    /** @brief Server -> Client: closes a full device/session snapshot. */
    VMXDECK_MSG_SNAPSHOT_END = 0x07U,
    /** @brief Command accepted and applied. */
    VMXDECK_MSG_ACK = 0x08U,
    /** @brief Command rejected; see `vmxDeckAck_t::status`. */
    VMXDECK_MSG_NACK = 0x09U,
    /** @brief Server -> Client: orderly host shutdown (0-byte payload). */
    VMXDECK_MSG_SERVER_GOODBYE = 0x0AU,

    /* Server -> Client VMX State Notifications (0x10 - 0x2F) */
    /** @brief Audio endpoint discovered or enumerated in snapshot. */
    VMXDECK_MSG_DEVICE_ADDED = 0x10U,
    /** @brief Audio endpoint removed from mixer. */
    VMXDECK_MSG_DEVICE_REMOVED = 0x11U,
    /**
     * @brief Incremental device property delta
     *        (masked by `vmxDeckDeviceUpdated_t::fieldMask`).
     */
    VMXDECK_MSG_DEVICE_UPDATED = 0x12U,
    /** @brief Audio session discovered or enumerated in snapshot. */
    VMXDECK_MSG_SESSION_ADDED = 0x20U,
    /** @brief Audio session expired or removed. */
    VMXDECK_MSG_SESSION_REMOVED = 0x21U,
    /**
     * @brief Incremental session property delta
     *        (masked by `vmxDeckSessionUpdated_t::fieldMask`).
     */
    VMXDECK_MSG_SESSION_UPDATED = 0x22U,
    /** @brief Packed batch of live device/session peak meter samples. */
    VMXDECK_MSG_PEAK_BATCH = 0x28U,

    /* Client -> Server Commands (0x30 - 0x3F) */
    /** @brief Set target audio device volume (`vmxDeckUq115_t`). */
    VMXDECK_MSG_SET_DEVICE_VOLUME = 0x30U,
    /** @brief Set target audio device mute state. */
    VMXDECK_MSG_SET_DEVICE_MUTE = 0x31U,
    /** @brief Set target audio session volume (`vmxDeckUq115_t`). */
    VMXDECK_MSG_SET_SESSION_VOLUME = 0x32U,
    /** @brief Set target audio session mute state. */
    VMXDECK_MSG_SET_SESSION_MUTE = 0x33U,
    /** @brief Update peak sampling interval in ms (0 disables). */
    VMXDECK_MSG_SET_PEAK_PERIOD = 0x34U,
} vmxDeckMsgType_t;

/** @brief Protocol codec and command execution status codes. */
typedef enum vmxDeckStatus
{
    /** @brief Operation succeeded. */
    VMXDECK_STATUS_OK = 0U,
    /** @brief Unrecognized `vmxDeckMsgType_t` value. */
    VMXDECK_STATUS_ERR_UNKNOWN_MSG = 1U,
    /** @brief Malformed, out-of-range, or truncated payload. */
    VMXDECK_STATUS_ERR_BAD_PAYLOAD = 2U,
    /** @brief Referenced device or session handle does not exist. */
    VMXDECK_STATUS_ERR_NOT_FOUND = 3U,
    /** @brief Target does not support the requested control operation. */
    VMXDECK_STATUS_ERR_UNSUPPORTED = 4U,
    /** @brief OS audio backend rejected or failed the operation. */
    VMXDECK_STATUS_ERR_BACKEND_FAILED = 5U,
    /** @brief Message not permitted in the current session state. */
    VMXDECK_STATUS_ERR_INVALID_STATE = 6U,
    /** @brief Unsupported protocol version in packet header. */
    VMXDECK_STATUS_ERR_VERSION_MISMATCH = 7U,
} vmxDeckStatus_t;

/**
 * @brief Wire representation of
 *        [`vmx::AudioDevice::State`](https://kohsh.github.io/vmx/classvmx_1_1AudioDevice.html).
 */
typedef enum vmxDeckDeviceState
{
    VMXDECK_DEVICE_STATE_UNKNOWN     = 0U,
    VMXDECK_DEVICE_STATE_ACTIVE      = 1U,
    VMXDECK_DEVICE_STATE_DISABLED    = 2U,
    VMXDECK_DEVICE_STATE_NOT_PRESENT = 3U,
    VMXDECK_DEVICE_STATE_UNPLUGGED   = 4U,
} vmxDeckDeviceState_t;

/**
 * @brief Wire representation of
 *        [`vmx::AudioSession::State`](https://kohsh.github.io/vmx/classvmx_1_1AudioSession.html).
 */
typedef enum vmxDeckSessionState
{
    VMXDECK_SESSION_STATE_UNKNOWN  = 0U,
    VMXDECK_SESSION_STATE_ACTIVE   = 1U,
    VMXDECK_SESSION_STATE_INACTIVE = 2U,
    VMXDECK_SESSION_STATE_EXPIRED  = 3U,
} vmxDeckSessionState_t;

/**
 * @brief Wire representation of
 *        [`vmx::AudioSession::ControlCapability`](https://kohsh.github.io/vmx/classvmx_1_1AudioSession.html).
 */
typedef enum vmxDeckControlCapability
{
    /** @brief Read-only / control unavailable on this OS or session. */
    VMXDECK_CONTROL_UNSUPPORTED = 0U,
    /** @brief Waiting for OS authorization (e.g. macOS audio capture TCC). */
    VMXDECK_CONTROL_PENDING_AUTH = 1U,
    /** @brief Volume and mute control supported. */
    VMXDECK_CONTROL_FULL = 2U,
} vmxDeckControlCapability_t;

/** @brief Discriminator for entries inside `vmxDeckPeakBatch_t`. */
typedef enum vmxDeckPeakTargetKind
{
    /** @brief Handle refers to an audio device. */
    VMXDECK_PEAK_TARGET_DEVICE = 0U,
    /** @brief Handle refers to an audio session. */
    VMXDECK_PEAK_TARGET_SESSION = 1U,
} vmxDeckPeakTargetKind_t;

/**
 * @brief Fixed 6-byte packet header preceding every message payload on the
 *        wire.
 */
typedef struct vmxDeckHeader
{
    /** @brief Protocol version (`VMXDECK_PROTOCOL_VERSION`). */
    uint8_t version;
    /** @brief Message discriminator (`vmxDeckMsgType_t`). */
    uint8_t msgType;
    /** @brief Bitmask of `VMXDECK_FLAG_NONE` / `VMXDECK_FLAG_ACK_REQUESTED`. */
    uint8_t flags;
    /** @brief Sender-monotonic sequence number for correlating ACK/NACK. */
    uint8_t seq;
    /** @brief Byte length of the serialized payload following the header. */
    uint16_t payloadLen;
} vmxDeckHeader_t;

/** @brief Payload for `VMXDECK_MSG_CLIENT_HELLO`. */
typedef struct vmxDeckClientHello
{
    /** @brief Client's maximum supported encoded wire frame size. */
    uint16_t maxFrameSize;
    /**
     * @brief Desired peak sampling interval in ms (0 = keep server default).
     */
    uint16_t requestedPeakPeriodMs;
    /** @brief Reserved capability bitmask (currently 0). */
    uint32_t capabilities;
} vmxDeckClientHello_t;

/** @brief Payload for `VMXDECK_MSG_SERVER_HELLO`. */
typedef struct vmxDeckServerHello
{
    /** @brief Server's maximum supported encoded wire frame size. */
    uint16_t maxFrameSize;
    /** @brief Active peak sampling period applied for this session. */
    uint16_t activePeakPeriodMs;
    /** @brief Monotonic server session counter incremented on handshake. */
    uint32_t sessionEpoch;
    /** @brief Reserved capability bitmask (currently 0). */
    uint32_t capabilities;
} vmxDeckServerHello_t;

/** @brief Payload for `VMXDECK_MSG_PING` and `VMXDECK_MSG_PONG`. */
typedef struct vmxDeckPingPong
{
    /** @brief Sender-local millisecond timestamp echoed verbatim in PONG. */
    uint32_t timestampMs;
} vmxDeckPingPong_t;

/** @brief Payload for `VMXDECK_MSG_SNAPSHOT_BEGIN`. */
typedef struct vmxDeckSnapshotBegin
{
    /** @brief Monotonic snapshot ID matched by `VMXDECK_MSG_SNAPSHOT_END`. */
    uint32_t snapshotId;
    /** @brief Number of `VMXDECK_MSG_DEVICE_ADDED` frames to follow. */
    uint16_t deviceCount;
    /** @brief Number of `VMXDECK_MSG_SESSION_ADDED` frames to follow. */
    uint16_t sessionCount;
} vmxDeckSnapshotBegin_t;

/** @brief Payload for `VMXDECK_MSG_SNAPSHOT_END`. */
typedef struct vmxDeckSnapshotEnd
{
    /** @brief Matches the opening `vmxDeckSnapshotBegin_t::snapshotId`. */
    uint32_t snapshotId;
} vmxDeckSnapshotEnd_t;

/** @brief Payload for `VMXDECK_MSG_ACK` and `VMXDECK_MSG_NACK`. */
typedef struct vmxDeckAck
{
    /** @brief Sequence number of the command being acknowledged. */
    uint8_t refSeq;
    /** @brief Message type of the command being acknowledged. */
    uint8_t refMsgType;
    /** @brief Execution outcome (`vmxDeckStatus_t`). */
    uint8_t status;
} vmxDeckAck_t;

/** @brief Payload for `VMXDECK_MSG_DEVICE_ADDED`. */
typedef struct vmxDeckDeviceAdded
{
    /** @brief Server-assigned compact device handle. */
    uint16_t deviceHandle;
    /** @brief `vmxDeckDeviceState_t`. */
    uint8_t state;
    /** @brief Non-zero if this is the OS default output device. */
    uint8_t bIsDefault;
    /** @brief Master volume in UQ1.15. */
    vmxDeckUq115_t volume;
    /** @brief Non-zero if muted. */
    uint8_t bIsMuted;
    /** @brief Valid UTF-8 byte length in `vmxDeckDeviceAdded_t::name`. */
    uint8_t nameLen;
    /** @brief NUL-terminated UTF-8 display name. */
    char name[VMXDECK_MAX_NAME_LEN + 1U];
} vmxDeckDeviceAdded_t;

/** @brief Payload for `VMXDECK_MSG_DEVICE_REMOVED`. */
typedef struct vmxDeckDeviceRemoved
{
    /** @brief Handle of the removed audio device. */
    uint16_t deviceHandle;
} vmxDeckDeviceRemoved_t;

/**
 * @brief Payload for `VMXDECK_MSG_DEVICE_UPDATED`.
 *
 * Only members whose corresponding bit is set in
 * `vmxDeckDeviceUpdated_t::fieldMask` are serialized on the wire and valid after
 * decoding.
 */
typedef struct vmxDeckDeviceUpdated
{
    /** @brief Target audio device handle. */
    uint16_t deviceHandle;
    /**
     * @brief Non-zero subset of `VMXDECK_DEV_FIELD_ALL_VALID`
     *        (`VMXDECK_DEV_FIELD_NAME` .. `VMXDECK_DEV_FIELD_MUTE`).
     */
    uint8_t fieldMask;
    /** @brief Valid when `VMXDECK_DEV_FIELD_STATE` is set. */
    uint8_t state;
    /** @brief Valid when `VMXDECK_DEV_FIELD_DEFAULT` is set. */
    uint8_t bIsDefault;
    /** @brief Valid when `VMXDECK_DEV_FIELD_VOLUME` is set. */
    vmxDeckUq115_t volume;
    /** @brief Valid when `VMXDECK_DEV_FIELD_MUTE` is set. */
    uint8_t bIsMuted;
    /** @brief Valid when `VMXDECK_DEV_FIELD_NAME` is set. */
    uint8_t nameLen;
    /** @brief Valid when `VMXDECK_DEV_FIELD_NAME` is set. */
    char name[VMXDECK_MAX_NAME_LEN + 1U];
} vmxDeckDeviceUpdated_t;

/** @brief Payload for `VMXDECK_MSG_SESSION_ADDED`. */
typedef struct vmxDeckSessionAdded
{
    /** @brief Server-assigned compact session handle. */
    uint16_t sessionHandle;
    /** @brief Handle of the parent audio device. */
    uint16_t deviceHandle;
    /** @brief Owning OS process ID (0 if unavailable). */
    uint32_t processId;
    /** @brief `vmxDeckSessionState_t`. */
    uint8_t state;
    /** @brief `vmxDeckControlCapability_t`. */
    uint8_t controlCapability;
    /** @brief Non-zero for the OS system-sounds session. */
    uint8_t bIsSystemSounds;
    /** @brief Session volume in UQ1.15. */
    vmxDeckUq115_t volume;
    /** @brief Non-zero if muted. */
    uint8_t bIsMuted;
    /** @brief Valid UTF-8 byte length in `vmxDeckSessionAdded_t::name`. */
    uint8_t nameLen;
    /** @brief NUL-terminated UTF-8 display name. */
    char name[VMXDECK_MAX_NAME_LEN + 1U];
} vmxDeckSessionAdded_t;

/** @brief Payload for `VMXDECK_MSG_SESSION_REMOVED`. */
typedef struct vmxDeckSessionRemoved
{
    /** @brief Handle of the removed audio session. */
    uint16_t sessionHandle;
} vmxDeckSessionRemoved_t;

/**
 * @brief Payload for `VMXDECK_MSG_SESSION_UPDATED`.
 *
 * Only members whose corresponding bit is set in
 * `vmxDeckSessionUpdated_t::fieldMask` are serialized on the wire and valid after
 * decoding.
 */
typedef struct vmxDeckSessionUpdated
{
    /** @brief Target audio session handle. */
    uint16_t sessionHandle;
    /**
     * @brief Non-zero subset of `VMXDECK_SESS_FIELD_ALL_VALID`
     *        (`VMXDECK_SESS_FIELD_NAME` .. `VMXDECK_SESS_FIELD_MUTE`).
     */
    uint8_t fieldMask;
    /** @brief Valid when `VMXDECK_SESS_FIELD_STATE` is set. */
    uint8_t state;
    /** @brief Valid when `VMXDECK_SESS_FIELD_CONTROL_CAPABILITY` is set. */
    uint8_t controlCapability;
    /** @brief Valid when `VMXDECK_SESS_FIELD_VOLUME` is set. */
    vmxDeckUq115_t volume;
    /** @brief Valid when `VMXDECK_SESS_FIELD_MUTE` is set. */
    uint8_t bIsMuted;
    /** @brief Valid when `VMXDECK_SESS_FIELD_NAME` is set. */
    uint8_t nameLen;
    /** @brief Valid when `VMXDECK_SESS_FIELD_NAME` is set. */
    char name[VMXDECK_MAX_NAME_LEN + 1U];
} vmxDeckSessionUpdated_t;

/**
 * @brief Single device or session peak meter sample inside `vmxDeckPeakBatch_t`.
 */
typedef struct vmxDeckPeakEntry
{
    /** @brief `vmxDeckPeakTargetKind_t` (device vs. session). */
    uint8_t kind;
    /** @brief Target device or session handle. */
    uint16_t handle;
    /** @brief Instantaneous peak level in UQ1.15. */
    vmxDeckUq115_t peak;
} vmxDeckPeakEntry_t;

/** @brief Payload for `VMXDECK_MSG_PEAK_BATCH`. */
typedef struct vmxDeckPeakBatch
{
    /** @brief Number of valid entries in `vmxDeckPeakBatch_t::entries`. */
    uint8_t count;
    /** @brief Packed peak samples. */
    vmxDeckPeakEntry_t entries[VMXDECK_MAX_PEAK_BATCH_ENTRIES];
} vmxDeckPeakBatch_t;

/**
 * @brief Payload for `VMXDECK_MSG_SET_DEVICE_VOLUME` and
 *        `VMXDECK_MSG_SET_SESSION_VOLUME`.
 */
typedef struct vmxDeckSetVolume
{
    /** @brief Target device or session handle. */
    uint16_t handle;
    /** @brief Requested volume in UQ1.15. */
    vmxDeckUq115_t volume;
} vmxDeckSetVolume_t;

/**
 * @brief Payload for `VMXDECK_MSG_SET_DEVICE_MUTE` and `VMXDECK_MSG_SET_SESSION_MUTE`.
 */
typedef struct vmxDeckSetMute
{
    /** @brief Target device or session handle. */
    uint16_t handle;
    /** @brief Non-zero to mute, 0 to unmute. */
    uint8_t bIsMuted;
} vmxDeckSetMute_t;

/** @brief Payload for `VMXDECK_MSG_SET_PEAK_PERIOD`. */
typedef struct vmxDeckSetPeakPeriod
{
    /**
     * @brief Requested peak sampling period in ms (0 disables peak updates).
     */
    uint16_t periodMs;
} vmxDeckSetPeakPeriod_t;

/**
 * @brief Tagged union representing any decoded or outbound VMX Deck protocol
 *        message.
 *
 * The active member of `vmxDeckMessage_t::body` is selected by
 * `vmxDeckHeader_t::msgType`.
 */
typedef struct vmxDeckMessage
{
    /**
     * @brief Packet header; `vmxDeckHeader_t::msgType` selects the active union
     *        arm.
     */
    vmxDeckHeader_t header;
    union
    {
        vmxDeckClientHello_t    clientHello;
        vmxDeckServerHello_t    serverHello;
        vmxDeckPingPong_t       pingPong;
        vmxDeckSnapshotBegin_t  snapshotBegin;
        vmxDeckSnapshotEnd_t    snapshotEnd;
        vmxDeckAck_t            ack;
        vmxDeckDeviceAdded_t    deviceAdded;
        vmxDeckDeviceRemoved_t  deviceRemoved;
        vmxDeckDeviceUpdated_t  deviceUpdated;
        vmxDeckSessionAdded_t   sessionAdded;
        vmxDeckSessionRemoved_t sessionRemoved;
        vmxDeckSessionUpdated_t sessionUpdated;
        vmxDeckPeakBatch_t      peakBatch;
        vmxDeckSetVolume_t      setVolume;
        vmxDeckSetMute_t        setMute;
        vmxDeckSetPeakPeriod_t  setPeakPeriod;
    } body;
} vmxDeckMessage_t;

/* ==== Public Function Implementations ===================================== */

/**
 * @brief Clamps a raw UQ1.15 value to the valid range
 *        [VMXDECK_UQ1_15_ZERO, VMXDECK_UQ1_15_ONE].
 * @param value Raw UQ1.15 value.
 * @return Clamped value in [0x0000, 0x8000].
 */
static inline vmxDeckUq115_t
vmxDeckUq115Clamp(
    vmxDeckUq115_t value
)
{
    return (value > VMXDECK_UQ1_15_ONE) ? VMXDECK_UQ1_15_ONE : value;
}

/**
 * @brief Converts a normalized float in [0.0F, 1.0F] to UQ1.15 with
 *        round-to-nearest.
 *
 * NaN and negative inputs clamp to `VMXDECK_UQ1_15_ZERO`; values >= 1.0F clamp to
 * `VMXDECK_UQ1_15_ONE`.
 *
 * @param value Normalized volume or peak level.
 * @return Clamped UQ1.15 fixed-point representation.
 */
static inline vmxDeckUq115_t
vmxDeckUq115FromFloat(
    float value
)
{
    /* Reject NaN and negative values. */
    if (!(value > 0.0F))
    {
        return VMXDECK_UQ1_15_ZERO;
    }
    if (value >= 1.0F)
    {
        return VMXDECK_UQ1_15_ONE;
    }

    uint32_t scaled = (uint32_t)((value * (float)VMXDECK_UQ1_15_ONE) + 0.5F);
    if (scaled > (uint32_t)VMXDECK_UQ1_15_ONE)
    {
        return VMXDECK_UQ1_15_ONE;
    }
    return (vmxDeckUq115_t)scaled;
}

/**
 * @brief Converts a UQ1.15 fixed-point level to a normalized float in
 *        [0.0F, 1.0F].
 * @param value UQ1.15 level (values above `VMXDECK_UQ1_15_ONE` are clamped to
 *              1.0F).
 * @return Normalized floating-point level.
 */
static inline float
vmxDeckUq115ToFloat(
    vmxDeckUq115_t value
)
{
    vmxDeckUq115_t clamped = vmxDeckUq115Clamp(value);
    return (float)clamped / (float)VMXDECK_UQ1_15_ONE;
}

/** @} */ /* end of vmxdeck_wire_protocol */

#ifdef __cplusplus
}
#endif
