/**
 * @file web_client.c
 * @ingroup vso_web_client
 * @brief A VSO wire client for the browser, over `vso::client_core`.
 */

/* ==== Application Includes ================================================ */
#include <vso/web_client/web_client.h>

/* ==== Library Includes ==================================================== */
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <stdlib.h>
#include <string.h>

/* ==== Macros ============================================================== */

/** @brief Receive chunk size: one WebSocket message is usually smaller. */
#define VSO_WEB_RX_CAPACITY (4096U)
/** @brief Outgoing bytes held between JavaScript drains. */
#define VSO_WEB_TX_CAPACITY (8192U)
/** @brief Peak-hold decay runs at most this far behind, per tick. */
#define VSO_WEB_MAX_PEAK_DT_MS (250U)

/* ==== Types =============================================================== */

struct vsoWebClient
{
    vsoClientState_t state;
    vsoClientProto_t proto;
    uint8_t          rx[VSO_WEB_RX_CAPACITY];
    uint8_t          tx[VSO_WEB_TX_CAPACITY];
    uint32_t         txSize;
    uint32_t         lastTickMs;
    bool             bTicked;
};

/* ==== Forward Declarations ================================================ */

static bool  s_queueTx(const uint8_t *pFrame, size_t frameLen, void *pUserData);
static float s_unit(vsoUq115_t value);
static const vsoClientDevice_t *
s_deviceAt(const vsoWebClient_t *pClient, uint32_t index);
static const vsoClientSession_t *s_sessionAt(
    const vsoWebClient_t *pClient,
    uint32_t              index
); /* ==== Public Function Implementations ===================================== */
vsoWebClient_t *
vsoWebClientCreate
(
    void
)
{
    vsoWebClient_t *pClient = (vsoWebClient_t *)calloc(1U, sizeof(*pClient));
    if (pClient != NULL)
    {
        vsoClientStateInit(&pClient->state);
        vsoClientProtoInit(
            &pClient->proto, &pClient->state, s_queueTx, pClient
        );
    }
    return pClient;
}

void
vsoWebClientDestroy
(
    vsoWebClient_t *pClient
)
{
    free(pClient);
}

void
vsoWebClientLinkUp
(
    vsoWebClient_t *pClient,
    uint32_t        nowMs
)
{
    (void)vsoClientProtoRequestHelloNow(&pClient->proto, nowMs);
}

void
vsoWebClientLinkDown
(
    vsoWebClient_t *pClient,
    uint32_t        nowMs
)
{
    (void)vsoClientProtoNotifyLinkDown(&pClient->proto, nowMs);
    pClient->txSize = 0U; // Nothing queued for the old link is worth sending.
}

uint8_t *
vsoWebClientRxBuffer
(
    vsoWebClient_t *pClient
)
{
    return pClient->rx;
}

uint32_t
vsoWebClientRxCapacity
(
    void
)
{
    return VSO_WEB_RX_CAPACITY;
}

bool
vsoWebClientFeed
(
    vsoWebClient_t *pClient,
    uint32_t        len,
    uint32_t        nowMs
)
{
    if (len > VSO_WEB_RX_CAPACITY)
    {
        len = VSO_WEB_RX_CAPACITY;
    }
    return vsoClientProtoFeedBytes(&pClient->proto, pClient->rx, len, nowMs);
}

bool
vsoWebClientTick
(
    vsoWebClient_t *pClient,
    uint32_t        nowMs
)
{
    bool bChanged = vsoClientProtoTick(&pClient->proto, nowMs);
    if (pClient->bTicked)
    {
        uint32_t dtMs = nowMs - pClient->lastTickMs;
        if (dtMs > VSO_WEB_MAX_PEAK_DT_MS)
        {
            dtMs = VSO_WEB_MAX_PEAK_DT_MS;
        }
        bChanged = vsoClientStateTickPeaks(&pClient->state, dtMs) || bChanged;
    }
    pClient->lastTickMs = nowMs;
    pClient->bTicked    = true;
    return bChanged;
}

const uint8_t *
vsoWebClientTxData
(
    const vsoWebClient_t *pClient
)
{
    return pClient->tx;
}

uint32_t
vsoWebClientTxSize
(
    const vsoWebClient_t *pClient
)
{
    return pClient->txSize;
}

void
vsoWebClientTxClear
(
    vsoWebClient_t *pClient
)
{
    pClient->txSize = 0U;
}

uint32_t
vsoWebClientRevision
(
    const vsoWebClient_t *pClient
)
{
    return pClient->state.revision;
}

uint32_t
vsoWebClientLinkState
(
    const vsoWebClient_t *pClient
)
{
    return (uint32_t)pClient->proto.linkState;
}

uint32_t
vsoWebClientEpoch
(
    const vsoWebClient_t *pClient
)
{
    return pClient->proto.diag.sessionEpoch;
}

uint32_t
vsoWebClientDeviceCount
(
    const vsoWebClient_t *pClient
)
{
    return pClient->state.deviceCount;
}

uint32_t
vsoWebClientDeviceHandle
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? pDev->handle : 0U;
}

const char *
vsoWebClientDeviceName
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? pDev->name : "";
}

float
vsoWebClientDeviceVolume
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? s_unit(pDev->volume) : 0.0F;
}

float
vsoWebClientDevicePeak
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? s_unit(pDev->peakHold) : 0.0F;
}

bool
vsoWebClientDeviceMuted
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) && (pDev->bIsMuted != 0U);
}

bool
vsoWebClientDeviceIsDefault
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) && (pDev->bIsDefault != 0U);
}

uint32_t
vsoWebClientSessionCount
(
    const vsoWebClient_t *pClient
)
{
    return pClient->state.sessionCount;
}

uint32_t
vsoWebClientSessionHandle
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? pSess->handle : 0U;
}

uint32_t
vsoWebClientSessionDevice
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? pSess->deviceHandle : 0U;
}

const char *
vsoWebClientSessionName
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? pSess->name : "";
}

float
vsoWebClientSessionVolume
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? s_unit(pSess->volume) : 0.0F;
}

float
vsoWebClientSessionPeak
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? s_unit(pSess->peakHold) : 0.0F;
}

bool
vsoWebClientSessionMuted
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) && (pSess->bIsMuted != 0U);
}

bool
vsoWebClientSessionControllable
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) && (pSess->controlCapability == VSO_CONTROL_FULL);
}

bool
vsoWebClientSessionIsSystemSounds
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    const vsoClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) && (pSess->bIsSystemSounds != 0U);
}

void
vsoWebClientSetVolume
(
    vsoWebClient_t *pClient,
    bool            bIsDevice,
    uint32_t        handle,
    float           volume,
    uint32_t        nowMs
)
{
    if (!(volume >= 0.0F)) // also catches NaN
    {
        volume = 0.0F;
    }
    if (volume > 1.0F)
    {
        volume = 1.0F;
    }
    const vsoUq115_t value =
        (vsoUq115_t)((volume * (float)VSO_UQ1_15_ONE) + 0.5F);
    vsoClientProtoRequestVolume(
        &pClient->proto, bIsDevice, (uint16_t)handle, value, nowMs
    );
}

bool
vsoWebClientSetMute
(
    vsoWebClient_t *pClient,
    bool            bIsDevice,
    uint32_t        handle,
    bool            bMuted
)
{
    return vsoClientProtoSendMute(
        &pClient->proto, bIsDevice, (uint16_t)handle, bMuted
    );
}

bool
vsoWebClientSetPeakPeriod
(
    vsoWebClient_t *pClient,
    uint32_t        periodMs
)
{
    if (periodMs > UINT16_MAX)
    {
        periodMs = UINT16_MAX;
    }
    return vsoClientProtoSendPeakPeriod(&pClient->proto, (uint16_t)periodMs);
}

/* ==== Static Function Implementations ===================================== */

/** @brief `client_proto`'s transmit hook: appends a frame for JavaScript. */
static bool
s_queueTx
(
    const uint8_t *pFrame,
    size_t         frameLen,
    void          *pUserData
)
{
    vsoWebClient_t *pClient = (vsoWebClient_t *)pUserData;
    if ((size_t)(VSO_WEB_TX_CAPACITY - pClient->txSize) < frameLen)
    {
        return false; // JavaScript has not drained; the proto retries.
    }
    memcpy(&pClient->tx[pClient->txSize], pFrame, frameLen);
    pClient->txSize += (uint32_t)frameLen;
    return true;
}

static float
s_unit
(
    vsoUq115_t value
)
{
    return (float)value / (float)VSO_UQ1_15_ONE;
}

static const vsoClientDevice_t *
s_deviceAt
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    return (index < pClient->state.deviceCount) ? &pClient->state.devices[index]
                                                : NULL;
}

static const vsoClientSession_t *
s_sessionAt
(
    const vsoWebClient_t *pClient,
    uint32_t              index
)
{
    return (index < pClient->state.sessionCount)
               ? &pClient->state.sessions[index]
               : NULL;
}
