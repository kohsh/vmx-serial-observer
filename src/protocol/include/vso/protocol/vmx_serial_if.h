#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==== Protocol Version & Sizing Constants ================================ */

#define VSO_PROTOCOL_VERSION        ((uint8_t)1u)
#define VSO_FRAME_DELIMITER         ((uint8_t)0x00u)
#define VSO_INVALID_HANDLE          ((uint16_t)0u)

#define VSO_MAX_NAME_LEN            ((size_t)64u)
#define VSO_HEADER_SIZE             ((size_t)6u)
#define VSO_CRC_SIZE                ((size_t)2u)
#define VSO_MAX_PAYLOAD_SIZE        ((size_t)256u)
#define VSO_MAX_RAW_PACKET_SIZE     (VSO_HEADER_SIZE + VSO_MAX_PAYLOAD_SIZE + VSO_CRC_SIZE)

/* Worst-case COBS overhead: 1 overhead byte per 254 bytes + 1 leading byte. */
#define VSO_COBS_MAX_ENCODED_SIZE(n) ((size_t)(n) + ((size_t)(n) / 254u) + 1u)

/* Max encoded frame bytes on the wire including trailing 0x00 delimiter. */
#define VSO_MAX_ENCODED_FRAME_SIZE  (VSO_COBS_MAX_ENCODED_SIZE(VSO_MAX_RAW_PACKET_SIZE) + 1u)

/* Peak batch wire size: 1 byte count + N * (1 kind + 2 handle + 2 peak) <= 256. */
#define VSO_MAX_PEAK_BATCH_ENTRIES  ((size_t)50u)

/* ==== UQ1.15 Fixed-Point Volume / Peak Representation ==================== */

typedef uint16_t vso_uq1_15_t;

#define VSO_UQ1_15_FRAC_BITS        (15u)
#define VSO_UQ1_15_ZERO             ((vso_uq1_15_t)0x0000u)
#define VSO_UQ1_15_ONE              ((vso_uq1_15_t)0x8000u) /* 32768 == 1.0 */

static inline vso_uq1_15_t
vso_uq1_15_clamp(vso_uq1_15_t value)
{
    return (value > VSO_UQ1_15_ONE) ? VSO_UQ1_15_ONE : value;
}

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

static inline float
vso_uq1_15_to_float(vso_uq1_15_t value)
{
    vso_uq1_15_t clamped = vso_uq1_15_clamp(value);
    return (float)clamped / (float)VSO_UQ1_15_ONE;
}

/* ==== Wire Enumerations ================================================== */

typedef enum vso_msg_type
{
    /* Link & Session Control (0x01 - 0x0F) */
    VSO_MSG_CLIENT_HELLO       = 0x01u,
    VSO_MSG_SERVER_HELLO       = 0x02u,
    VSO_MSG_PING               = 0x03u,
    VSO_MSG_PONG               = 0x04u,
    VSO_MSG_REQUEST_SNAPSHOT   = 0x05u,
    VSO_MSG_SNAPSHOT_BEGIN     = 0x06u,
    VSO_MSG_SNAPSHOT_END       = 0x07u,
    VSO_MSG_ACK                = 0x08u,
    VSO_MSG_NACK               = 0x09u,

    /* Server -> Client VMX State Notifications (0x10 - 0x2F) */
    VSO_MSG_DEVICE_ADDED       = 0x10u,
    VSO_MSG_DEVICE_REMOVED     = 0x11u,
    VSO_MSG_DEVICE_UPDATED     = 0x12u,
    VSO_MSG_SESSION_ADDED      = 0x20u,
    VSO_MSG_SESSION_REMOVED    = 0x21u,
    VSO_MSG_SESSION_UPDATED    = 0x22u,
    VSO_MSG_PEAK_BATCH         = 0x28u,

    /* Client -> Server Commands (0x30 - 0x3F) */
    VSO_MSG_SET_DEVICE_VOLUME  = 0x30u,
    VSO_MSG_SET_DEVICE_MUTE    = 0x31u,
    VSO_MSG_SET_SESSION_VOLUME = 0x32u,
    VSO_MSG_SET_SESSION_MUTE   = 0x33u,
    VSO_MSG_SET_PEAK_PERIOD    = 0x34u
} vso_msg_type_t;

typedef enum vso_status
{
    VSO_STATUS_OK                   = 0u,
    VSO_STATUS_ERR_UNKNOWN_MSG      = 1u,
    VSO_STATUS_ERR_BAD_PAYLOAD      = 2u,
    VSO_STATUS_ERR_NOT_FOUND        = 3u,
    VSO_STATUS_ERR_UNSUPPORTED      = 4u,
    VSO_STATUS_ERR_BACKEND_FAILED   = 5u,
    VSO_STATUS_ERR_INVALID_STATE    = 6u,
    VSO_STATUS_ERR_VERSION_MISMATCH = 7u
} vso_status_t;

typedef enum vso_device_state
{
    VSO_DEVICE_STATE_UNKNOWN     = 0u,
    VSO_DEVICE_STATE_ACTIVE      = 1u,
    VSO_DEVICE_STATE_DISABLED    = 2u,
    VSO_DEVICE_STATE_NOT_PRESENT = 3u,
    VSO_DEVICE_STATE_UNPLUGGED   = 4u
} vso_device_state_t;

typedef enum vso_session_state
{
    VSO_SESSION_STATE_UNKNOWN  = 0u,
    VSO_SESSION_STATE_ACTIVE   = 1u,
    VSO_SESSION_STATE_INACTIVE = 2u,
    VSO_SESSION_STATE_EXPIRED  = 3u
} vso_session_state_t;

typedef enum vso_control_capability
{
    VSO_CONTROL_UNSUPPORTED  = 0u,
    VSO_CONTROL_PENDING_AUTH = 1u,
    VSO_CONTROL_FULL         = 2u
} vso_control_capability_t;

typedef enum vso_peak_target_kind
{
    VSO_PEAK_TARGET_DEVICE  = 0u,
    VSO_PEAK_TARGET_SESSION = 1u
} vso_peak_target_kind_t;

/* Header flags bitmask */
#define VSO_FLAG_NONE               ((uint8_t)0x00u)
#define VSO_FLAG_ACK_REQUESTED      ((uint8_t)(1u << 0))

/* Device update field bitmask */
#define VSO_DEV_FIELD_NAME          ((uint8_t)(1u << 0))
#define VSO_DEV_FIELD_STATE         ((uint8_t)(1u << 1))
#define VSO_DEV_FIELD_DEFAULT       ((uint8_t)(1u << 2))
#define VSO_DEV_FIELD_VOLUME        ((uint8_t)(1u << 3))
#define VSO_DEV_FIELD_MUTE          ((uint8_t)(1u << 4))
#define VSO_DEV_FIELD_ALL_VALID     ((uint8_t)0x1Fu)

/* Session update field bitmask */
#define VSO_SESS_FIELD_NAME               ((uint8_t)(1u << 0))
#define VSO_SESS_FIELD_STATE              ((uint8_t)(1u << 1))
#define VSO_SESS_FIELD_CONTROL_CAPABILITY ((uint8_t)(1u << 2))
#define VSO_SESS_FIELD_VOLUME             ((uint8_t)(1u << 3))
#define VSO_SESS_FIELD_MUTE               ((uint8_t)(1u << 4))
#define VSO_SESS_FIELD_ALL_VALID          ((uint8_t)0x1Fu)

/* ==== Message Structures ================================================= */

typedef struct vso_header
{
    uint8_t  version;
    uint8_t  msg_type;
    uint8_t  flags;
    uint8_t  seq;
    uint16_t payload_len;
} vso_header_t;

typedef struct vso_client_hello
{
    uint16_t max_frame_size;
    uint16_t requested_peak_period_ms;
    uint32_t capabilities;
} vso_client_hello_t;

typedef struct vso_server_hello
{
    uint16_t max_frame_size;
    uint16_t active_peak_period_ms;
    uint32_t session_epoch;
    uint32_t capabilities;
} vso_server_hello_t;

typedef struct vso_ping_pong
{
    uint32_t timestamp_ms;
} vso_ping_pong_t;

typedef struct vso_snapshot_begin
{
    uint32_t snapshot_id;
    uint16_t device_count;
    uint16_t session_count;
} vso_snapshot_begin_t;

typedef struct vso_snapshot_end
{
    uint32_t snapshot_id;
} vso_snapshot_end_t;

typedef struct vso_ack
{
    uint8_t ref_seq;
    uint8_t ref_msg_type;
    uint8_t status;
} vso_ack_t;

typedef struct vso_device_added
{
    uint16_t     device_handle;
    uint8_t      state;
    uint8_t      is_default;
    vso_uq1_15_t volume;
    uint8_t      is_muted;
    uint8_t      name_len;
    char         name[VSO_MAX_NAME_LEN + 1u];
} vso_device_added_t;

typedef struct vso_device_removed
{
    uint16_t device_handle;
} vso_device_removed_t;

typedef struct vso_device_updated
{
    uint16_t     device_handle;
    uint8_t      field_mask;
    uint8_t      state;
    uint8_t      is_default;
    vso_uq1_15_t volume;
    uint8_t      is_muted;
    uint8_t      name_len;
    char         name[VSO_MAX_NAME_LEN + 1u];
} vso_device_updated_t;

typedef struct vso_session_added
{
    uint16_t     session_handle;
    uint16_t     device_handle;
    uint32_t     process_id;
    uint8_t      state;
    uint8_t      control_capability;
    uint8_t      is_system_sounds;
    vso_uq1_15_t volume;
    uint8_t      is_muted;
    uint8_t      name_len;
    char         name[VSO_MAX_NAME_LEN + 1u];
} vso_session_added_t;

typedef struct vso_session_removed
{
    uint16_t session_handle;
} vso_session_removed_t;

typedef struct vso_session_updated
{
    uint16_t     session_handle;
    uint8_t      field_mask;
    uint8_t      state;
    uint8_t      control_capability;
    vso_uq1_15_t volume;
    uint8_t      is_muted;
    uint8_t      name_len;
    char         name[VSO_MAX_NAME_LEN + 1u];
} vso_session_updated_t;

typedef struct vso_peak_entry
{
    uint8_t      kind;
    uint16_t     handle;
    vso_uq1_15_t peak;
} vso_peak_entry_t;

typedef struct vso_peak_batch
{
    uint8_t          count;
    vso_peak_entry_t entries[VSO_MAX_PEAK_BATCH_ENTRIES];
} vso_peak_batch_t;

typedef struct vso_set_volume
{
    uint16_t     handle;
    vso_uq1_15_t volume;
} vso_set_volume_t;

typedef struct vso_set_mute
{
    uint16_t handle;
    uint8_t  is_muted;
} vso_set_mute_t;

typedef struct vso_set_peak_period
{
    uint16_t period_ms;
} vso_set_peak_period_t;

typedef struct vso_message
{
    vso_header_t header;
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

#ifdef __cplusplus
}
#endif
