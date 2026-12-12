/**
 * @file web_client.c
 * @ingroup vmxdeck_web_client
 * @brief A VMX Deck wire client for the browser, over `vmxdeck::client_core`.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/web_client/web_client.h>

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_core/client_proto.h>
#include <vmxdeck/client_core/client_state.h>
#include <vmxdeck/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */
#include <stdlib.h>
#include <string.h>

/* ==== Macros ============================================================== */

/** @brief Receive chunk size: one WebSocket message is usually smaller. */
#define VMXDECK_WEB_RX_CAPACITY (4096U)
/** @brief Outgoing bytes held between JavaScript drains. */
#define VMXDECK_WEB_TX_CAPACITY (8192U)
/** @brief Peak-hold decay runs at most this far behind, per tick. */
#define VMXDECK_WEB_MAX_PEAK_DT_MS (250U)

/* ==== Types =============================================================== */

struct vmxDeckWebClient
{
    vmxDeckClientState_t state;
    vmxDeckClientProto_t proto;
    uint8_t              rx[VMXDECK_WEB_RX_CAPACITY];
    uint8_t              tx[VMXDECK_WEB_TX_CAPACITY];
    uint32_t             txSize;
    uint32_t             lastTickMs;
    bool                 bTicked;
};

/* ==== Forward Declarations ================================================ */

static bool  s_queueTx(const uint8_t *pFrame, size_t frameLen, void *pUserData);
static float s_unit(vmxDeckUq115_t value);
static const vmxDeckClientDevice_t *
s_deviceAt(const vmxDeckWebClient_t *pClient, uint32_t index);
static const vmxDeckClientSession_t *s_sessionAt(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
); /* ==== Public Function Implementations ===================================== */
vmxDeckWebClient_t *
vmxDeckWebClientCreate
(
    void
)
{
    vmxDeckWebClient_t *pClient =
        (vmxDeckWebClient_t *)calloc(1U, sizeof(*pClient));
    if (pClient != NULL)
    {
        vmxDeckClientStateInit(&pClient->state);
        vmxDeckClientProtoInit(
            &pClient->proto, &pClient->state, s_queueTx, pClient
        );
    }
    return pClient;
}

void
vmxDeckWebClientDestroy
(
    vmxDeckWebClient_t *pClient
)
{
    free(pClient);
}

void
vmxDeckWebClientLinkUp
(
    vmxDeckWebClient_t *pClient,
    uint32_t            nowMs
)
{
    (void)vmxDeckClientProtoRequestHelloNow(&pClient->proto, nowMs);
}

void
vmxDeckWebClientLinkDown
(
    vmxDeckWebClient_t *pClient,
    uint32_t            nowMs
)
{
    (void)vmxDeckClientProtoNotifyLinkDown(&pClient->proto, nowMs);
    pClient->txSize = 0U; // Nothing queued for the old link is worth sending.
}

uint8_t *
vmxDeckWebClientRxBuffer
(
    vmxDeckWebClient_t *pClient
)
{
    return pClient->rx;
}

uint32_t
vmxDeckWebClientRxCapacity
(
    void
)
{
    return VMXDECK_WEB_RX_CAPACITY;
}

bool
vmxDeckWebClientFeed
(
    vmxDeckWebClient_t *pClient,
    uint32_t            len,
    uint32_t            nowMs
)
{
    if (len > VMXDECK_WEB_RX_CAPACITY)
    {
        len = VMXDECK_WEB_RX_CAPACITY;
    }
    return vmxDeckClientProtoFeedBytes(
        &pClient->proto, pClient->rx, len, nowMs
    );
}

bool
vmxDeckWebClientTick
(
    vmxDeckWebClient_t *pClient,
    uint32_t            nowMs
)
{
    bool bChanged = vmxDeckClientProtoTick(&pClient->proto, nowMs);
    if (pClient->bTicked)
    {
        uint32_t dtMs = nowMs - pClient->lastTickMs;
        if (dtMs > VMXDECK_WEB_MAX_PEAK_DT_MS)
        {
            dtMs = VMXDECK_WEB_MAX_PEAK_DT_MS;
        }
        bChanged =
            vmxDeckClientStateTickPeaks(&pClient->state, dtMs) || bChanged;
    }
    pClient->lastTickMs = nowMs;
    pClient->bTicked    = true;
    return bChanged;
}

const uint8_t *
vmxDeckWebClientTxData
(
    const vmxDeckWebClient_t *pClient
)
{
    return pClient->tx;
}

uint32_t
vmxDeckWebClientTxSize
(
    const vmxDeckWebClient_t *pClient
)
{
    return pClient->txSize;
}

void
vmxDeckWebClientTxClear
(
    vmxDeckWebClient_t *pClient
)
{
    pClient->txSize = 0U;
}

uint32_t
vmxDeckWebClientRevision
(
    const vmxDeckWebClient_t *pClient
)
{
    return pClient->state.revision;
}

uint32_t
vmxDeckWebClientLinkState
(
    const vmxDeckWebClient_t *pClient
)
{
    return (uint32_t)pClient->proto.linkState;
}

uint32_t
vmxDeckWebClientEpoch
(
    const vmxDeckWebClient_t *pClient
)
{
    return pClient->proto.diag.sessionEpoch;
}

uint32_t
vmxDeckWebClientDeviceCount
(
    const vmxDeckWebClient_t *pClient
)
{
    return pClient->state.deviceCount;
}

uint32_t
vmxDeckWebClientDeviceHandle
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? pDev->handle : 0U;
}

const char *
vmxDeckWebClientDeviceName
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? pDev->name : "";
}

float
vmxDeckWebClientDeviceVolume
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? s_unit(pDev->volume) : 0.0F;
}

float
vmxDeckWebClientDevicePeak
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) ? s_unit(pDev->peakHold) : 0.0F;
}

bool
vmxDeckWebClientDeviceMuted
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) && (pDev->bIsMuted != 0U);
}

bool
vmxDeckWebClientDeviceIsDefault
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientDevice_t *pDev = s_deviceAt(pClient, index);
    return (pDev != NULL) && (pDev->bIsDefault != 0U);
}

uint32_t
vmxDeckWebClientSessionCount
(
    const vmxDeckWebClient_t *pClient
)
{
    return pClient->state.sessionCount;
}

uint32_t
vmxDeckWebClientSessionHandle
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? pSess->handle : 0U;
}

uint32_t
vmxDeckWebClientSessionDevice
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? pSess->deviceHandle : 0U;
}

const char *
vmxDeckWebClientSessionName
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? pSess->name : "";
}

float
vmxDeckWebClientSessionVolume
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? s_unit(pSess->volume) : 0.0F;
}

float
vmxDeckWebClientSessionPeak
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) ? s_unit(pSess->peakHold) : 0.0F;
}

bool
vmxDeckWebClientSessionMuted
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) && (pSess->bIsMuted != 0U);
}

bool
vmxDeckWebClientSessionControllable
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) &&
           (pSess->controlCapability == VMXDECK_CONTROL_FULL);
}

bool
vmxDeckWebClientSessionIsSystemSounds
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    const vmxDeckClientSession_t *pSess = s_sessionAt(pClient, index);
    return (pSess != NULL) && (pSess->bIsSystemSounds != 0U);
}

void
vmxDeckWebClientSetVolume
(
    vmxDeckWebClient_t *pClient,
    bool                bIsDevice,
    uint32_t            handle,
    float               volume,
    uint32_t            nowMs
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
    const vmxDeckUq115_t value =
        (vmxDeckUq115_t)((volume * (float)VMXDECK_UQ1_15_ONE) + 0.5F);
    vmxDeckClientProtoRequestVolume(
        &pClient->proto, bIsDevice, (uint16_t)handle, value, nowMs
    );
}

bool
vmxDeckWebClientSetMute
(
    vmxDeckWebClient_t *pClient,
    bool                bIsDevice,
    uint32_t            handle,
    bool                bMuted
)
{
    return vmxDeckClientProtoSendMute(
        &pClient->proto, bIsDevice, (uint16_t)handle, bMuted
    );
}

bool
vmxDeckWebClientSetPeakPeriod
(
    vmxDeckWebClient_t *pClient,
    uint32_t            periodMs
)
{
    if (periodMs > UINT16_MAX)
    {
        periodMs = UINT16_MAX;
    }
    return vmxDeckClientProtoSendPeakPeriod(
        &pClient->proto, (uint16_t)periodMs
    );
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
    vmxDeckWebClient_t *pClient = (vmxDeckWebClient_t *)pUserData;
    if ((size_t)(VMXDECK_WEB_TX_CAPACITY - pClient->txSize) < frameLen)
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
    vmxDeckUq115_t value
)
{
    return (float)value / (float)VMXDECK_UQ1_15_ONE;
}

static const vmxDeckClientDevice_t *
s_deviceAt
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    return (index < pClient->state.deviceCount) ? &pClient->state.devices[index]
                                                : NULL;
}

static const vmxDeckClientSession_t *
s_sessionAt
(
    const vmxDeckWebClient_t *pClient,
    uint32_t                  index
)
{
    return (index < pClient->state.sessionCount)
               ? &pClient->state.sessions[index]
               : NULL;
}
