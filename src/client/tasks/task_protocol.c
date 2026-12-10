/**
 * @file task_protocol.c
 * @ingroup vso_client_firmware
 * @brief `ProtocolTask` implementation (zero globals, zero STM32/FreeRTOS
 *        headers).
 */

/* ==== Application Includes ================================================ */
#include "task_protocol.h"
#include "system_context.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Forward Declarations ================================================ */

static const char *s_linkStateName(vsoClientLinkState_t state);
static size_t s_linkRxRead(vsoSystem_t *pSys, uint8_t *pDst, size_t maxLen);
static bool   s_handleUsbEvents(vsoSystem_t *pSys, uint32_t nowMs);
static void   s_drainRxBytes(
    vsoSystem_t *pSys,
    uint8_t     *pRxChunk,
    size_t       chunkCap,
    uint32_t     nowMs,
    bool        *pFullChanged,
    bool        *pPeakOnly
);
static void s_updateStatusLed(
    vsoSystem_t         *pSys,
    vsoClientLinkState_t linkState,
    uint32_t             nowMs,
    uint32_t            *pLastLedMs,
    bool                *pLedBlink
);

/* ==== Public Function Implementations ===================================== */

void
vsoTaskProtocol
(
    void *pArg
)
{
    vsoSystem_t         *pSys = (vsoSystem_t *)pArg;
    uint8_t              rxChunk[128];
    uint32_t             lastLedMs     = 0U;
    bool                 bLedBlink     = false;
    vsoClientLinkState_t prevLinkState = VSO_LINK_DISCONNECTED;
    vsoOsTask_t         *pSelfTask     = vsoOsTaskCurrent(&pSys->os.api);

    /*
     * Initialize USB-C CDC after OS scheduler is live so USB IRQs can safely
     * notify tasks.
     */
    bool bUsbOk = vsoSystemStartUsb(pSys, pSelfTask);
    if (vsoSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        const char *pBanner =
            (pSys->pBoard != NULL && pSys->pBoard->pBootBanner != NULL)
                ? pSys->pBoard->pBootBanner
                : "VSO boot";
        const char *pUartLabel =
            (pSys->pBoard != NULL && pSys->pBoard->pDebugUartLabel != NULL)
                ? pSys->pBoard->pDebugUartLabel
                : "UART";

        /*
         * Dedicated separation on real hardware: USB-C CDC = production
         * protocol, board debug UART = debug console exclusively.
         */
        vsoSerialUartSetRxTask(&pSys->devices.serialUart, NULL);
        vsoSystemDebugLog(
            pSys, "%s | prod=USB-C CDC (%s) | debug=%s", pBanner,
            bUsbOk ? "started" : "init-failed", pUartLabel
        );
    }
    else
    {
        vsoSerialUartSetRxTask(&pSys->devices.serialUart, pSelfTask);
    }

    for (;;)
    {
        /*
         * Wake immediately on USB/UART RX or USB lifecycle ISR notification, or
         * every 25 ms for timers.
         */
        (void)vsoOsTaskNotifyTake(&pSys->os.api, 25U);
        uint32_t nowMs = vsoOsNowMs(&pSys->os.api);

        bool bPeakOnly    = false;
        bool bFullChanged = false;
        bool bLinkChanged = s_handleUsbEvents(pSys, nowMs);

        s_drainRxBytes(
            pSys, rxChunk, sizeof(rxChunk), nowMs, &bFullChanged, &bPeakOnly
        );

        /*
         * Advance handshake retry, keepalive PING, link timeout, and volume
         * coalescer.
         */
        vsoClientLinkState_t linkState  = VSO_LINK_DISCONNECTED;
        vsoAppMode_t         curMode    = VSO_APP_MODE_MIXER_LIST;
        uint32_t             epoch      = 0U;
        uint32_t             reconnects = 0U;
        size_t               devCount   = 0U;
        size_t               sessCount  = 0U;
        if (vsoOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VSO_OS_WAIT_FOREVER
            ))
        {
            uint32_t revBefore = pSys->core.audioState.revision;
            if (vsoClientProtoTick(&pSys->core.proto, nowMs))
            {
                bLinkChanged = true;
            }
            if (pSys->core.audioState.revision != revBefore)
            {
                bFullChanged = true;
            }
            linkState  = pSys->core.proto.linkState;
            curMode    = pSys->core.app.mode;
            epoch      = pSys->core.proto.diag.sessionEpoch;
            reconnects = pSys->core.proto.diag.reconnects;
            devCount   = pSys->core.audioState.deviceCount;
            sessCount  = pSys->core.audioState.sessionCount;
            vsoOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }

        if (linkState != prevLinkState)
        {
            vsoSystemDebugLog(
                pSys,
                "Link: %s -> %s (epoch=%lu devs=%u sess=%u reconnects=%lu)",
                s_linkStateName(prevLinkState), s_linkStateName(linkState),
                (unsigned long)epoch, (unsigned)devCount, (unsigned)sessCount,
                (unsigned long)reconnects
            );
            prevLinkState = linkState;
            bLinkChanged  = true;
            if (linkState != VSO_LINK_READY)
            {
                /*
                 * Immediately extinguish solid-ON LED when leaving READY so
                 * disconnect is visible at once.
                 */
                bLedBlink = false;
                lastLedMs = nowMs;
                vsoSystemSetStatusLed(pSys, false);
            }
        }

        if (bLinkChanged || bFullChanged)
        {
            vsoSystemMarkDirtyStrips(pSys, vsoSystemAllStrips(pSys));
        }
        else if (bPeakOnly)
        {
            vsoSystemMarkDirtyStrips(
                pSys, vsoUiPeakDirtyMask(curMode, &pSys->core.display)
            );
        }

        s_updateStatusLed(pSys, linkState, nowMs, &lastLedMs, &bLedBlink);
    }
}

/* ==== Static Function Implementations ===================================== */

static const char *
s_linkStateName
(
    vsoClientLinkState_t state
)
{
    switch (state)
    {
        case VSO_LINK_DISCONNECTED: return "DISCONNECTED";
        case VSO_LINK_HANDSHAKING: return "HANDSHAKING";
        case VSO_LINK_SYNCING: return "SYNCING";
        case VSO_LINK_READY: return "READY";
        default: return "UNKNOWN";
    }
}

static size_t
s_linkRxRead
(
    vsoSystem_t *pSys,
    uint8_t     *pDst,
    size_t       maxLen
)
{
    if (vsoSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        /*
         * USB-equipped hardware: debug UART is log-only; never consume protocol
         * bytes from it.
         */
        return vsoSerialUsbRead(&pSys->devices.serialUsb, pDst, maxLen);
    }
    return vsoSerialUartRead(&pSys->devices.serialUart, pDst, maxLen);
}

static bool
s_handleUsbEvents
(
    vsoSystem_t *pSys,
    uint32_t     nowMs
)
{
    if (!vsoSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        return false;
    }

    bool     bLinkChanged = false;
    uint32_t usbEv        = vsoSerialUsbTakeEvents(&pSys->devices.serialUsb);

    if ((usbEv & VSO_USB_EVENT_CONFIGURED) != 0U)
    {
        vsoSystemDebugLog(pSys, "USB-C CDC configured by host");
    }

    if ((usbEv & (VSO_USB_EVENT_DTR_DROPPED | VSO_USB_EVENT_DISCONNECTED)) !=
        0U)
    {
        const char *pCause = ((usbEv & VSO_USB_EVENT_DISCONNECTED) != 0U)
                                 ? "bus disconnect/suspend"
                                 : "DTR dropped";
        vsoSystemDebugLog(
            pSys, "USB-C host closed/disconnected (%s) -> immediate link down",
            pCause
        );
        if (vsoOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VSO_OS_WAIT_FOREVER
            ))
        {
            if (vsoClientProtoNotifyLinkDown(&pSys->core.proto, nowMs))
            {
                bLinkChanged = true;
            }
            vsoOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }
    }

    if ((usbEv & VSO_USB_EVENT_DTR_ASSERTED) != 0U)
    {
        vsoSystemDebugLog(
            pSys,
            "USB-C host opened port (DTR asserted) -> immediate CLIENT_HELLO"
        );
        if (vsoOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VSO_OS_WAIT_FOREVER
            ))
        {
            if (vsoClientProtoRequestHelloNow(&pSys->core.proto, nowMs))
            {
                bLinkChanged = true;
            }
            vsoOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }
    }

    return bLinkChanged;
}

static void
s_drainRxBytes
(
    vsoSystem_t *pSys,
    uint8_t     *pRxChunk,
    size_t       chunkCap,
    uint32_t     nowMs,
    bool        *pFullChanged,
    bool        *pPeakOnly
)
{
    /*
     * Drain all queued protocol bytes (USB-C CDC on USB-equipped hardware; UART
     * in emulator).
     */
    size_t bytesRead = s_linkRxRead(pSys, pRxChunk, chunkCap);
    while (bytesRead > 0U)
    {
        if (vsoOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VSO_OS_WAIT_FOREVER
            ))
        {
            uint32_t             revBefore = pSys->core.audioState.revision;
            vsoClientLinkState_t lsBefore  = pSys->core.proto.linkState;
            if (vsoClientProtoFeedBytes(
                    &pSys->core.proto, pRxChunk, bytesRead, nowMs
                ))
            {
                if (pSys->core.audioState.revision != revBefore ||
                    pSys->core.proto.linkState != lsBefore)
                {
                    *pFullChanged = true;
                }
                else
                {
                    *pPeakOnly = true;
                }
            }
            vsoOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }
        bytesRead = s_linkRxRead(pSys, pRxChunk, chunkCap);
    }
}

static void
s_updateStatusLed
(
    vsoSystem_t         *pSys,
    vsoClientLinkState_t linkState,
    uint32_t             nowMs,
    uint32_t            *pLastLedMs,
    bool                *pLedBlink
)
{
    /* Status LED: solid ON when READY, 2 Hz blink while waiting. */
    if (linkState == VSO_LINK_READY)
    {
        vsoSystemSetStatusLed(pSys, true);
    }
    else if ((nowMs - *pLastLedMs) >= 500U)
    {
        *pLastLedMs = nowMs;
        *pLedBlink  = !(*pLedBlink);
        vsoSystemSetStatusLed(pSys, *pLedBlink);
    }
}
