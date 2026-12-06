/**
 * @file vmx_serial_if.h
 * @brief Public C11 wire ABI, enumerations, fixed-point helpers, and message structures
 *        for the VMX Serial Observer binary protocol.
 *
 * Shared verbatim between the C++20 host applications (`server/main.cpp`, `server_test_client/main.cpp`)
 * and the bare-metal STM32F4 firmware (`client/main.c`), requiring zero dynamic allocation.
 *
 * @defgroup vso_wire_protocol Wire Protocol (C11)
 * @brief COBS-framed, CRC-16-verified, little-endian serial protocol for VMX audio state.
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==== Protocol Version & Sizing Constants ================================ */

#define VSO_PROTOCOL_VERSION        ((uint8_t)1u)    /**< Current wire protocol version. */
#define VSO_FRAME_DELIMITER         ((uint8_t)0x00u) /**< COBS frame terminator byte on the wire. */
#define VSO_INVALID_HANDLE          ((uint16_t)0u)   /**< Reserved sentinel handle (never assigned). */

#define VSO_MAX_NAME_LEN            ((size_t)64u)    /**< Maximum UTF-8 name byte length (excluding NUL). */
#define VSO_HEADER_SIZE             ((size_t)6u)     /**< Serialized header size in bytes. */
#define VSO_CRC_SIZE                ((size_t)2u)     /**< Appended CRC-16/CCITT-FALSE trailer size in bytes. */
#define VSO_MAX_PAYLOAD_SIZE        ((size_t)256u)   /**< Maximum message payload size in bytes. */
#define VSO_MAX_RAW_PACKET_SIZE     (VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE + VSO_CRC_SIZE) /**< Max pre-COBS packet + CRC size. */

/** @brief Worst-case COBS encoded size for @p n raw bytes (excluding trailing delimiter). */
#define VSO_COBS_MAX_ENCODED_SIZE(n) ((size_t)(n) + ((size_t)(n) / 254u) + 1u)

/** @brief Maximum encoded wire frame size in bytes, including trailing 0x00 delimiter. */
#define VSO_MAX_ENCODED_FRAME_SIZE  (VSO_COBS_MAX_ENCODED_SIZE(VSO_MAX_RAW_PACKET_SIZE) + 1u)

/** @brief Maximum entries in a single PEAK_BATCH payload (1 count + 50 * 5 bytes <= 256). */
#define VSO_MAX_PEAK_BATCH_ENTRIES  ((size_t)50u)

/* ==== UQ1.15 Fixed-Point Volume / Peak Representation ==================== */

/**
 * @brief Unsigned Q1.15 fixed-point scalar for normalized audio levels in [0.0, 1.0].
 *
 * Encodes 0.0 as `0x0000` and 1.0 as `0x8000` (32768), giving exact endpoints and
 * ~0.003% resolution with shift-friendly integer arithmetic on microcontrollers.
 */
typedef uint16_t vso_uq1_15_t;

#define VSO_UQ1_15_FRAC_BITS        (15u)                 /**< Fractional bit count for UQ1.15. */
#define VSO_UQ1_15_ZERO             ((vso_uq1_15_t)0x0000u) /**< Fixed-point representation of 0.0. */
#define VSO_UQ1_15_ONE              ((vso_uq1_15_t)0x8000u) /**< Fixed-point representation of 1.0 (32768). */

/**
 * @brief Clamps a raw UQ1.15 value to the valid range [VSO_UQ1_15_ZERO, VSO_UQ1_15_ONE].
 * @param value Raw UQ1.15 value.
 * @return Clamped value in [0x0000, 0x8000].
 */
static inline vso_uq1_15_t
vso_uq1_15_clamp(vso_uq1_15_t value)
{
    return (value > VSO_UQ1_15_ONE) ? VSO_UQ1_15_ONE : value;
}

/**
 * @brief Converts a normalized float in [0.0f, 1.0f] to UQ1.15 with round-to-nearest.
 *
 * NaN and negative inputs clamp to `VSO_UQ1_15_ZERO`; values >= 1.0f clamp to `VSO_UQ1_15_ONE`.
 *
 * @param value Normalized volume or peak level.
 * @return Clamped UQ1.15 fixed-point representation.
 */
static inline vso_uq1_15_t
vso_uq1_15_from_float(float value)
{
    /* Reject NaN and negative values. */
    if (!(value > 0.0f))
    {
        return VSO_UQ1_15_ZERO;
    }
    if (value >= 1.0f)
    {
        return VSO_UQ1_15_ONE;
    }

    uint32_t scaled = (uint32_t)(value * (float)VSO_UQ1_15_ONE + 0.5f);
    if (scaled > (uint32_t)VSO_UQ1_15_ONE)
    {
        return VSO_UQ1_15_ONE;
    }
    return (vso_uq1_15_t)scaled;
}

/**
 * @brief Converts a UQ1.15 fixed-point level to a normalized float in [0.0f, 1.0f].
 * @param value UQ1.15 level (values above `VSO_UQ1_15_ONE` are clamped to 1.0f).
 * @return Normalized floating-point level.
 */
static inline float
vso_uq1_15_to_float(vso_uq1_15_t value)
{
    vso_uq1_15_t clamped = vso_uq1_15_clamp(value);
    return (float)clamped / (float)VSO_UQ1_15_ONE;
}

/* ==== Wire Enumerations ================================================== */

/** @brief Wire message type identifiers partitioned by direction and role. */
typedef enum vso_msg_type
{
    /* Link & Session Control (0x01 - 0x0F) */
    VSO_MSG_CLIENT_HELLO       = 0x01u, /**< Client -> Server: initiate handshake / resync. */
    VSO_MSG_SERVER_HELLO       = 0x02u, /**< Server -> Client: confirm session epoch & peak period. */
    VSO_MSG_PING               = 0x03u, /**< Bidirectional heartbeat probe carrying sender timestamp. */
    VSO_MSG_PONG               = 0x04u, /**< Heartbeat reply echoing the PING timestamp. */
    VSO_MSG_REQUEST_SNAPSHOT   = 0x05u, /**< Client -> Server: request an atomic full state snapshot. */
    VSO_MSG_SNAPSHOT_BEGIN     = 0x06u, /**< Server -> Client: opens a full device/session snapshot. */
    VSO_MSG_SNAPSHOT_END       = 0x07u, /**< Server -> Client: closes a full device/session snapshot. */
    VSO_MSG_ACK                = 0x08u, /**< Command accepted and applied. */
    VSO_MSG_NACK               = 0x09u, /**< Command rejected; see `vso_ack_t::status`. */
    VSO_MSG_SERVER_GOODBYE     = 0x0Au, /**< Server -> Client: orderly host shutdown notification (0-byte payload). */

    /* Server -> Client VMX State Notifications (0x10 - 0x2F) */
    VSO_MSG_DEVICE_ADDED       = 0x10u, /**< Audio endpoint discovered or enumerated in snapshot. */
    VSO_MSG_DEVICE_REMOVED     = 0x11u, /**< Audio endpoint removed from mixer. */
    VSO_MSG_DEVICE_UPDATED     = 0x12u, /**< Incremental device property delta (masked by `vso_device_updated_t::field_mask`). */
    VSO_MSG_SESSION_ADDED      = 0x20u, /**< Audio session discovered or enumerated in snapshot. */
    VSO_MSG_SESSION_REMOVED    = 0x21u, /**< Audio session expired or removed. */
    VSO_MSG_SESSION_UPDATED    = 0x22u, /**< Incremental session property delta (masked by `vso_session_updated_t::field_mask`). */
    VSO_MSG_PEAK_BATCH         = 0x28u, /**< Packed batch of live device/session peak meter samples. */

    /* Client -> Server Commands (0x30 - 0x3F) */
    VSO_MSG_SET_DEVICE_VOLUME  = 0x30u, /**< Set target audio device volume (`vso_uq1_15_t`). */
    VSO_MSG_SET_DEVICE_MUTE    = 0x31u, /**< Set target audio device mute state. */
    VSO_MSG_SET_SESSION_VOLUME = 0x32u, /**< Set target audio session volume (`vso_uq1_15_t`). */
    VSO_MSG_SET_SESSION_MUTE   = 0x33u, /**< Set target audio session mute state. */
    VSO_MSG_SET_PEAK_PERIOD    = 0x34u  /**< Update peak sampling interval in ms (0 disables). */
} vso_msg_type_t;

/** @brief Protocol codec and command execution status codes. */
typedef enum vso_status
{
    VSO_STATUS_OK                   = 0u, /**< Operation succeeded. */
    VSO_STATUS_ERR_UNKNOWN_MSG      = 1u, /**< Unrecognized `vso_msg_type_t` value. */
    VSO_STATUS_ERR_BAD_PAYLOAD      = 2u, /**< Malformed, out-of-range, or truncated payload. */
    VSO_STATUS_ERR_NOT_FOUND        = 3u, /**< Referenced device or session handle does not exist. */
    VSO_STATUS_ERR_UNSUPPORTED      = 4u, /**< Target does not support the requested control operation. */
    VSO_STATUS_ERR_BACKEND_FAILED   = 5u, /**< OS audio backend rejected or failed the operation. */
    VSO_STATUS_ERR_INVALID_STATE    = 6u, /**< Message not permitted in the current session state. */
    VSO_STATUS_ERR_VERSION_MISMATCH = 7u  /**< Unsupported protocol version in packet header. */
} vso_status_t;

/** @brief Wire representation of [`vmx::AudioDevice::State`](https://kohsh.github.io/vmx/classvmx_1_1AudioDevice.html). */
typedef enum vso_device_state
{
    VSO_DEVICE_STATE_UNKNOWN     = 0u,
    VSO_DEVICE_STATE_ACTIVE      = 1u,
    VSO_DEVICE_STATE_DISABLED    = 2u,
    VSO_DEVICE_STATE_NOT_PRESENT = 3u,
    VSO_DEVICE_STATE_UNPLUGGED   = 4u
} vso_device_state_t;

/** @brief Wire representation of [`vmx::AudioSession::State`](https://kohsh.github.io/vmx/classvmx_1_1AudioSession.html). */
typedef enum vso_session_state
{
    VSO_SESSION_STATE_UNKNOWN  = 0u,
    VSO_SESSION_STATE_ACTIVE   = 1u,
    VSO_SESSION_STATE_INACTIVE = 2u,
    VSO_SESSION_STATE_EXPIRED  = 3u
} vso_session_state_t;

/** @brief Wire representation of [`vmx::AudioSession::ControlCapability`](https://kohsh.github.io/vmx/classvmx_1_1AudioSession.html). */
typedef enum vso_control_capability
{
    VSO_CONTROL_UNSUPPORTED  = 0u, /**< Read-only / control unavailable on this OS or session. */
    VSO_CONTROL_PENDING_AUTH = 1u, /**< Waiting for OS authorization (e.g. macOS audio capture TCC). */
    VSO_CONTROL_FULL         = 2u  /**< Volume and mute control supported. */
} vso_control_capability_t;

/** @brief Discriminator for entries inside `vso_peak_batch_t`. */
typedef enum vso_peak_target_kind
{
    VSO_PEAK_TARGET_DEVICE  = 0u, /**< Handle refers to an audio device. */
    VSO_PEAK_TARGET_SESSION = 1u  /**< Handle refers to an audio session. */
} vso_peak_target_kind_t;

/** @name Header Flag Bits
 * @{ */
#define VSO_FLAG_NONE               ((uint8_t)0x00u)      /**< No header flags set. */
#define VSO_FLAG_ACK_REQUESTED      ((uint8_t)(1u << 0))  /**< Sender expects an explicit ACK/NACK reply. */
/** @} */

/** @name Device Update Field Mask Bits
 * Bitmask values for `vso_device_updated_t::field_mask`.
 * @{ */
#define VSO_DEV_FIELD_NAME          ((uint8_t)(1u << 0))
#define VSO_DEV_FIELD_STATE         ((uint8_t)(1u << 1))
#define VSO_DEV_FIELD_DEFAULT       ((uint8_t)(1u << 2))
#define VSO_DEV_FIELD_VOLUME        ((uint8_t)(1u << 3))
#define VSO_DEV_FIELD_MUTE          ((uint8_t)(1u << 4))
#define VSO_DEV_FIELD_ALL_VALID     ((uint8_t)0x1Fu)      /**< Union of all valid device update bits. */
/** @} */

/** @name Session Update Field Mask Bits
 * Bitmask values for `vso_session_updated_t::field_mask`.
 * @{ */
#define VSO_SESS_FIELD_NAME               ((uint8_t)(1u << 0))
#define VSO_SESS_FIELD_STATE              ((uint8_t)(1u << 1))
#define VSO_SESS_FIELD_CONTROL_CAPABILITY ((uint8_t)(1u << 2))
#define VSO_SESS_FIELD_VOLUME             ((uint8_t)(1u << 3))
#define VSO_SESS_FIELD_MUTE               ((uint8_t)(1u << 4))
#define VSO_SESS_FIELD_ALL_VALID          ((uint8_t)0x1Fu) /**< Union of all valid session update bits. */
/** @} */

/* ==== Message Structures ================================================= */

/** @brief Fixed 6-byte packet header preceding every message payload on the wire. */
typedef struct vso_header
{
    uint8_t  version;     /**< Protocol version (`VSO_PROTOCOL_VERSION`). */
    uint8_t  msg_type;    /**< Message discriminator (`vso_msg_type_t`). */
    uint8_t  flags;       /**< Bitmask of `VSO_FLAG_NONE` / `VSO_FLAG_ACK_REQUESTED`. */
    uint8_t  seq;         /**< Sender-monotonic sequence number for correlating ACK/NACK. */
    uint16_t payload_len; /**< Byte length of the serialized payload following the header. */
} vso_header_t;

/** @brief Payload for `VSO_MSG_CLIENT_HELLO`. */
typedef struct vso_client_hello
{
    uint16_t max_frame_size;           /**< Client's maximum supported encoded wire frame size. */
    uint16_t requested_peak_period_ms; /**< Desired peak sampling interval in ms (0 = keep server default). */
    uint32_t capabilities;             /**< Reserved capability bitmask (currently 0). */
} vso_client_hello_t;

/** @brief Payload for `VSO_MSG_SERVER_HELLO`. */
typedef struct vso_server_hello
{
    uint16_t max_frame_size;        /**< Server's maximum supported encoded wire frame size. */
    uint16_t active_peak_period_ms; /**< Active peak sampling period applied for this session. */
    uint32_t session_epoch;         /**< Monotonic server session counter incremented on each handshake. */
    uint32_t capabilities;          /**< Reserved capability bitmask (currently 0). */
} vso_server_hello_t;

/** @brief Payload for `VSO_MSG_PING` and `VSO_MSG_PONG`. */
typedef struct vso_ping_pong
{
    uint32_t timestamp_ms; /**< Sender-local millisecond timestamp echoed verbatim in PONG. */
} vso_ping_pong_t;

/** @brief Payload for `VSO_MSG_SNAPSHOT_BEGIN`. */
typedef struct vso_snapshot_begin
{
    uint32_t snapshot_id;   /**< Monotonic snapshot identifier matched by `VSO_MSG_SNAPSHOT_END`. */
    uint16_t device_count;  /**< Number of `VSO_MSG_DEVICE_ADDED` frames to follow. */
    uint16_t session_count; /**< Number of `VSO_MSG_SESSION_ADDED` frames to follow. */
} vso_snapshot_begin_t;

/** @brief Payload for `VSO_MSG_SNAPSHOT_END`. */
typedef struct vso_snapshot_end
{
    uint32_t snapshot_id; /**< Matches the opening `vso_snapshot_begin_t::snapshot_id`. */
} vso_snapshot_end_t;

/** @brief Payload for `VSO_MSG_ACK` and `VSO_MSG_NACK`. */
typedef struct vso_ack
{
    uint8_t ref_seq;      /**< Sequence number of the command being acknowledged. */
    uint8_t ref_msg_type; /**< Message type of the command being acknowledged. */
    uint8_t status;       /**< Execution outcome (`vso_status_t`). */
} vso_ack_t;

/** @brief Payload for `VSO_MSG_DEVICE_ADDED`. */
typedef struct vso_device_added
{
    uint16_t     device_handle;            /**< Server-assigned compact device handle. */
    uint8_t      state;                    /**< `vso_device_state_t`. */
    uint8_t      is_default;               /**< Non-zero if this is the OS default output device. */
    vso_uq1_15_t volume;                   /**< Master volume in UQ1.15. */
    uint8_t      is_muted;                 /**< Non-zero if muted. */
    uint8_t      name_len;                 /**< Valid UTF-8 byte length in `vso_device_added_t::name`. */
    char         name[VSO_MAX_NAME_LEN + 1u]; /**< NUL-terminated UTF-8 display name. */
} vso_device_added_t;

/** @brief Payload for `VSO_MSG_DEVICE_REMOVED`. */
typedef struct vso_device_removed
{
    uint16_t device_handle; /**< Handle of the removed audio device. */
} vso_device_removed_t;

/**
 * @brief Payload for `VSO_MSG_DEVICE_UPDATED`.
 *
 * Only members whose corresponding bit is set in `vso_device_updated_t::field_mask`
 * are serialized on the wire and valid after decoding.
 */
typedef struct vso_device_updated
{
    uint16_t     device_handle;
    uint8_t      field_mask;               /**< Non-zero subset of `VSO_DEV_FIELD_ALL_VALID` (`VSO_DEV_FIELD_NAME` .. `VSO_DEV_FIELD_MUTE`). */
    uint8_t      state;                    /**< Valid when `VSO_DEV_FIELD_STATE` is set. */
    uint8_t      is_default;               /**< Valid when `VSO_DEV_FIELD_DEFAULT` is set. */
    vso_uq1_15_t volume;                   /**< Valid when `VSO_DEV_FIELD_VOLUME` is set. */
    uint8_t      is_muted;                 /**< Valid when `VSO_DEV_FIELD_MUTE` is set. */
    uint8_t      name_len;                 /**< Valid when `VSO_DEV_FIELD_NAME` is set. */
    char         name[VSO_MAX_NAME_LEN + 1u]; /**< Valid when `VSO_DEV_FIELD_NAME` is set. */
} vso_device_updated_t;

/** @brief Payload for `VSO_MSG_SESSION_ADDED`. */
typedef struct vso_session_added
{
    uint16_t     session_handle;           /**< Server-assigned compact session handle. */
    uint16_t     device_handle;            /**< Handle of the parent audio device. */
    uint32_t     process_id;               /**< Owning OS process ID (0 if unavailable). */
    uint8_t      state;                    /**< `vso_session_state_t`. */
    uint8_t      control_capability;       /**< `vso_control_capability_t`. */
    uint8_t      is_system_sounds;         /**< Non-zero for the OS system-sounds session. */
    vso_uq1_15_t volume;                   /**< Session volume in UQ1.15. */
    uint8_t      is_muted;                 /**< Non-zero if muted. */
    uint8_t      name_len;                 /**< Valid UTF-8 byte length in `vso_session_added_t::name`. */
    char         name[VSO_MAX_NAME_LEN + 1u]; /**< NUL-terminated UTF-8 display name. */
} vso_session_added_t;

/** @brief Payload for `VSO_MSG_SESSION_REMOVED`. */
typedef struct vso_session_removed
{
    uint16_t session_handle; /**< Handle of the removed audio session. */
} vso_session_removed_t;

/**
 * @brief Payload for `VSO_MSG_SESSION_UPDATED`.
 *
 * Only members whose corresponding bit is set in `vso_session_updated_t::field_mask`
 * are serialized on the wire and valid after decoding.
 */
typedef struct vso_session_updated
{
    uint16_t     session_handle;
    uint8_t      field_mask;               /**< Non-zero subset of `VSO_SESS_FIELD_ALL_VALID` (`VSO_SESS_FIELD_NAME` .. `VSO_SESS_FIELD_MUTE`). */
    uint8_t      state;                    /**< Valid when `VSO_SESS_FIELD_STATE` is set. */
    uint8_t      control_capability;       /**< Valid when `VSO_SESS_FIELD_CONTROL_CAPABILITY` is set. */
    vso_uq1_15_t volume;                   /**< Valid when `VSO_SESS_FIELD_VOLUME` is set. */
    uint8_t      is_muted;                 /**< Valid when `VSO_SESS_FIELD_MUTE` is set. */
    uint8_t      name_len;                 /**< Valid when `VSO_SESS_FIELD_NAME` is set. */
    char         name[VSO_MAX_NAME_LEN + 1u]; /**< Valid when `VSO_SESS_FIELD_NAME` is set. */
} vso_session_updated_t;

/** @brief Single device or session peak meter sample inside `vso_peak_batch_t`. */
typedef struct vso_peak_entry
{
    uint8_t      kind;   /**< `vso_peak_target_kind_t` (device vs. session). */
    uint16_t     handle; /**< Target device or session handle. */
    vso_uq1_15_t peak;   /**< Instantaneous peak level in UQ1.15. */
} vso_peak_entry_t;

/** @brief Payload for `VSO_MSG_PEAK_BATCH`. */
typedef struct vso_peak_batch
{
    uint8_t          count;                             /**< Number of valid entries in `vso_peak_batch_t::entries`. */
    vso_peak_entry_t entries[VSO_MAX_PEAK_BATCH_ENTRIES]; /**< Packed peak samples. */
} vso_peak_batch_t;

/** @brief Payload for `VSO_MSG_SET_DEVICE_VOLUME` and `VSO_MSG_SET_SESSION_VOLUME`. */
typedef struct vso_set_volume
{
    uint16_t     handle; /**< Target device or session handle. */
    vso_uq1_15_t volume; /**< Requested volume in UQ1.15. */
} vso_set_volume_t;

/** @brief Payload for `VSO_MSG_SET_DEVICE_MUTE` and `VSO_MSG_SET_SESSION_MUTE`. */
typedef struct vso_set_mute
{
    uint16_t handle;   /**< Target device or session handle. */
    uint8_t  is_muted; /**< Non-zero to mute, 0 to unmute. */
} vso_set_mute_t;

/** @brief Payload for `VSO_MSG_SET_PEAK_PERIOD`. */
typedef struct vso_set_peak_period
{
    uint16_t period_ms; /**< Requested peak sampling period in ms (0 disables peak updates). */
} vso_set_peak_period_t;

/**
 * @brief Tagged union representing any decoded or outbound VSO protocol message.
 *
 * The active member of `vso_message_t::body` is selected by `vso_header_t::msg_type`.
 */
typedef struct vso_message
{
    vso_header_t header; /**< Packet header; `vso_header_t::msg_type` selects the active union arm. */
    union
    {
        vso_client_hello_t    client_hello;
        vso_server_hello_t    server_hello;
        vso_ping_pong_t       ping_pong;
        vso_snapshot_begin_t  snapshot_begin;
        vso_snapshot_end_t    snapshot_end;
        vso_ack_t             ack;
        vso_device_added_t    device_added;
        vso_device_removed_t  device_removed;
        vso_device_updated_t  device_updated;
        vso_session_added_t   session_added;
        vso_session_removed_t session_removed;
        vso_session_updated_t session_updated;
        vso_peak_batch_t      peak_batch;
        vso_set_volume_t      set_volume;
        vso_set_mute_t        set_mute;
        vso_set_peak_period_t set_peak_period;
    } body;
} vso_message_t;

/** @} */ /* end of vso_wire_protocol */

#ifdef __cplusplus
}
#endif
