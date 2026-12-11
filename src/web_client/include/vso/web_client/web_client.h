/**
 * @file web_client.h
 * @brief A VSO wire client for the browser: `vso::client_core` behind a
 *        small C API that JavaScript drives across the WebAssembly boundary.
 *
 * @defgroup vso_web_client Web Client Glue (C11)
 * @brief `vsoWebClient_t`: the browser mixer's protocol engine. JavaScript
 *        does only the WebSocket I/O and the page; this runs the real
 *        `client_proto` handshake, snapshot, heartbeat and volume
 *        coalescing, and keeps the mixer model in `client_state`.
 *
 * The page's loop:
 * - copy each received WebSocket message into `vsoWebClientRxBuffer()`
 *   (in chunks of at most `vsoWebClientRxCapacity()`) and call
 *   `vsoWebClientFeed()`;
 * - call `vsoWebClientTick()` every frame;
 * - after any call, send `vsoWebClientTxData()` / `vsoWebClientTxSize()`
 *   if non-empty, then `vsoWebClientTxClear()`;
 * - redraw when `vsoWebClientRevision()` changes.
 *
 * Every time is a millisecond clock (`performance.now()`); volumes and
 * peaks are 0.0 to 1.0. Indices run over the current devices or sessions;
 * handles name them on the wire.
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief One browser client (opaque). */
typedef struct vsoWebClient vsoWebClient_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Allocates and initialises a client; NULL if out of memory. */
vsoWebClient_t *vsoWebClientCreate(void);
/** @brief Frees a client from `vsoWebClientCreate()`. */
void vsoWebClientDestroy(vsoWebClient_t *pClient);

/** @brief The socket opened: say CLIENT_HELLO now. */
void vsoWebClientLinkUp(vsoWebClient_t *pClient, uint32_t nowMs);
/** @brief The socket closed: forget the mixer and wait for the next link. */
void vsoWebClientLinkDown(vsoWebClient_t *pClient, uint32_t nowMs);

/** @brief Where JavaScript copies received bytes before `Feed()`. */
uint8_t *vsoWebClientRxBuffer(vsoWebClient_t *pClient);
/** @brief Size of the receive buffer, in bytes. */
uint32_t vsoWebClientRxCapacity(void);
/**
 * @brief Decodes @p len bytes from the receive buffer.
 * @return True if the mixer model changed.
 */
bool vsoWebClientFeed(vsoWebClient_t *pClient, uint32_t len, uint32_t nowMs);
/**
 * @brief Runs timers: hello retries, pings, link timeout, coalesced
 *        volume, peak-hold decay.
 * @return True if the mixer model changed.
 */
bool vsoWebClientTick(vsoWebClient_t *pClient, uint32_t nowMs);

/** @brief Bytes waiting to be sent (whole frames). */
const uint8_t *vsoWebClientTxData(const vsoWebClient_t *pClient);
/** @brief How many bytes `vsoWebClientTxData()` holds. */
uint32_t vsoWebClientTxSize(const vsoWebClient_t *pClient);
/** @brief Marks the pending bytes as sent. */
void vsoWebClientTxClear(vsoWebClient_t *pClient);

/** @brief Bumped on every change to the mixer model. */
uint32_t vsoWebClientRevision(const vsoWebClient_t *pClient);
/** @brief `vsoClientLinkState_t`: 0 disconnected ... 3 ready. */
uint32_t vsoWebClientLinkState(const vsoWebClient_t *pClient);
/** @brief The server's session epoch from the last handshake. */
uint32_t vsoWebClientEpoch(const vsoWebClient_t *pClient);

/** @brief Number of devices. */
uint32_t vsoWebClientDeviceCount(const vsoWebClient_t *pClient);
/** @brief Device @p index's wire handle (0 if out of range). */
uint32_t
vsoWebClientDeviceHandle(const vsoWebClient_t *pClient, uint32_t index);
/** @brief Device @p index's NUL-terminated name ("" if out of range). */
const char *
vsoWebClientDeviceName(const vsoWebClient_t *pClient, uint32_t index);
/** @brief Device @p index's volume, 0.0 to 1.0. */
float vsoWebClientDeviceVolume(const vsoWebClient_t *pClient, uint32_t index);
/** @brief Device @p index's current peak, 0.0 to 1.0. */
float vsoWebClientDevicePeak(const vsoWebClient_t *pClient, uint32_t index);
/** @brief True if device @p index is muted. */
bool vsoWebClientDeviceMuted(const vsoWebClient_t *pClient, uint32_t index);
/** @brief True if device @p index is the default output. */
bool vsoWebClientDeviceIsDefault(const vsoWebClient_t *pClient, uint32_t index);

/** @brief Number of sessions. */
uint32_t vsoWebClientSessionCount(const vsoWebClient_t *pClient);
/** @brief Session @p index's wire handle (0 if out of range). */
uint32_t
vsoWebClientSessionHandle(const vsoWebClient_t *pClient, uint32_t index);
/** @brief The handle of the device session @p index plays on. */
uint32_t
vsoWebClientSessionDevice(const vsoWebClient_t *pClient, uint32_t index);
/** @brief Session @p index's NUL-terminated name ("" if out of range). */
const char *
vsoWebClientSessionName(const vsoWebClient_t *pClient, uint32_t index);
/** @brief Session @p index's volume, 0.0 to 1.0. */
float vsoWebClientSessionVolume(const vsoWebClient_t *pClient, uint32_t index);
/** @brief Session @p index's current peak, 0.0 to 1.0. */
float vsoWebClientSessionPeak(const vsoWebClient_t *pClient, uint32_t index);
/** @brief True if session @p index is muted. */
bool vsoWebClientSessionMuted(const vsoWebClient_t *pClient, uint32_t index);
/** @brief True if the host lets clients change session @p index. */
bool
vsoWebClientSessionControllable(const vsoWebClient_t *pClient, uint32_t index);
/** @brief True for the OS system sounds session. */
bool vsoWebClientSessionIsSystemSounds(
    const vsoWebClient_t *pClient,
    uint32_t              index
);

/**
 * @brief Sets a device's (@p bIsDevice) or session's volume, 0.0 to 1.0.
 *        Updates the model at once; rapid changes are coalesced on the wire.
 */
void vsoWebClientSetVolume(
    vsoWebClient_t *pClient,
    bool            bIsDevice,
    uint32_t        handle,
    float           volume,
    uint32_t        nowMs
);
/** @brief Mutes or unmutes a device or session. @return True if sent. */
bool vsoWebClientSetMute(
    vsoWebClient_t *pClient,
    bool            bIsDevice,
    uint32_t        handle,
    bool            bMuted
);
/** @brief Asks for peaks every @p periodMs (0 stops). @return True if sent. */
bool vsoWebClientSetPeakPeriod(vsoWebClient_t *pClient, uint32_t periodMs);

#ifdef __cplusplus
}
#endif

/** @} */
