/**
 * @file task_protocol.c
 * @ingroup vmxdeck_client_firmware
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

static const char *s_linkStateName(vmxDeckClientLinkState_t state);
static size_t s_linkRxRead(vmxDeckSystem_t *pSys, uint8_t *pDst, size_t maxLen);
static bool   s_handleUsbEvents(vmxDeckSystem_t *pSys, uint32_t nowMs);
static void   s_drainRxBytes(
    vmxDeckSystem_t *pSys,
    uint8_t         *pRxChunk,
    size_t           chunkCap,
    uint32_t         nowMs,
    bool            *pFullChanged,
    bool            *pPeakOnly
);
static void s_updateStatusLed(
    vmxDeckSystem_t         *pSys,
    vmxDeckClientLinkState_t linkState,
    uint32_t                 nowMs,
    uint32_t                *pLastLedMs,
    bool                    *pLedBlink
);

/* ==== Public Function Implementations ===================================== */

void
vmxDeckTaskProtocol
(
    void *pArg
)
{
    vmxDeckSystem_t         *pSys = (vmxDeckSystem_t *)pArg;
    uint8_t                  rxChunk[128];
    uint32_t                 lastLedMs     = 0U;
    bool                     bLedBlink     = false;
    vmxDeckClientLinkState_t prevLinkState = VMXDECK_LINK_DISCONNECTED;
    vmxDeckOsTask_t         *pSelfTask = vmxDeckOsTaskCurrent(&pSys->os.api);

    /*
     * Initialize USB-C CDC after OS scheduler is live so USB IRQs can safely
     * notify tasks.
     */
    bool bUsbOk = vmxDeckSystemStartUsb(pSys, pSelfTask);
    if (vmxDeckSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        const char *pBanner =
            (pSys->pBoard != NULL && pSys->pBoard->pBootBanner != NULL)
                ? pSys->pBoard->pBootBanner
                : "VMX Deck boot";
        const char *pUartLabel =
            (pSys->pBoard != NULL && pSys->pBoard->pDebugUartLabel != NULL)
                ? pSys->pBoard->pDebugUartLabel
                : "UART";

        /*
         * Dedicated separation on real hardware: USB-C CDC = production
         * protocol, board debug UART = debug console exclusively.
         */
        vmxDeckSerialUartSetRxTask(&pSys->devices.serialUart, NULL);
        vmxDeckSystemDebugLog(
            pSys, "%s | prod=USB-C CDC (%s) | debug=%s", pBanner,
            bUsbOk ? "started" : "init-failed", pUartLabel
        );
    }
    else
    {
        vmxDeckSerialUartSetRxTask(&pSys->devices.serialUart, pSelfTask);
    }

    for (;;)
    {
        /*
         * Wake immediately on USB/UART RX or USB lifecycle ISR notification, or
         * every 25 ms for timers.
         */
        (void)vmxDeckOsTaskNotifyTake(&pSys->os.api, 25U);
        uint32_t nowMs = vmxDeckOsNowMs(&pSys->os.api);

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
        vmxDeckClientLinkState_t linkState  = VMXDECK_LINK_DISCONNECTED;
        vmxDeckAppMode_t         curMode    = VMXDECK_APP_MODE_MIXER_LIST;
        uint32_t                 epoch      = 0U;
        uint32_t                 reconnects = 0U;
        size_t                   devCount   = 0U;
        size_t                   sessCount  = 0U;
        if (vmxDeckOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VMXDECK_OS_WAIT_FOREVER
            ))
        {
            uint32_t revBefore = pSys->core.audioState.revision;
            if (vmxDeckClientProtoTick(&pSys->core.proto, nowMs))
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
            vmxDeckOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }

        if (linkState != prevLinkState)
        {
            vmxDeckSystemDebugLog(
                pSys,
                "Link: %s -> %s (epoch=%lu devs=%u sess=%u reconnects=%lu)",
                s_linkStateName(prevLinkState), s_linkStateName(linkState),
                (unsigned long)epoch, (unsigned)devCount, (unsigned)sessCount,
                (unsigned long)reconnects
            );
            prevLinkState = linkState;
            bLinkChanged  = true;
            if (linkState != VMXDECK_LINK_READY)
            {
                /*
                 * Immediately extinguish solid-ON LED when leaving READY so
                 * disconnect is visible at once.
                 */
                bLedBlink = false;
                lastLedMs = nowMs;
                vmxDeckSystemSetStatusLed(pSys, false);
            }
        }

        if (bLinkChanged || bFullChanged)
        {
            vmxDeckSystemMarkDirtyStrips(pSys, vmxDeckSystemAllStrips(pSys));
        }
        else if (bPeakOnly)
        {
            vmxDeckSystemMarkDirtyStrips(
                pSys, vmxDeckUiPeakDirtyMask(curMode, &pSys->core.display)
            );
        }

        s_updateStatusLed(pSys, linkState, nowMs, &lastLedMs, &bLedBlink);
    }
}

/* ==== Static Function Implementations ===================================== */

static const char *
s_linkStateName
(
    vmxDeckClientLinkState_t state
)
{
    switch (state)
    {
        case VMXDECK_LINK_DISCONNECTED: return "DISCONNECTED";
        case VMXDECK_LINK_HANDSHAKING: return "HANDSHAKING";
        case VMXDECK_LINK_SYNCING: return "SYNCING";
        case VMXDECK_LINK_READY: return "READY";
        default: return "UNKNOWN";
    }
}

static size_t
s_linkRxRead
(
    vmxDeckSystem_t *pSys,
    uint8_t         *pDst,
    size_t           maxLen
)
{
    if (vmxDeckSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        /*
         * USB-equipped hardware: debug UART is log-only; never consume protocol
         * bytes from it.
         */
        return vmxDeckSerialUsbRead(&pSys->devices.serialUsb, pDst, maxLen);
    }
    return vmxDeckSerialUartRead(&pSys->devices.serialUart, pDst, maxLen);
}

static bool
s_handleUsbEvents
(
    vmxDeckSystem_t *pSys,
    uint32_t         nowMs
)
{
    if (!vmxDeckSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        return false;
    }

    bool     bLinkChanged = false;
    uint32_t usbEv = vmxDeckSerialUsbTakeEvents(&pSys->devices.serialUsb);

    if ((usbEv & VMXDECK_USB_EVENT_CONFIGURED) != 0U)
    {
        vmxDeckSystemDebugLog(pSys, "USB-C CDC configured by host");
    }

    if ((usbEv & (VMXDECK_USB_EVENT_DTR_DROPPED |
                  VMXDECK_USB_EVENT_DISCONNECTED)) != 0U)
    {
        const char *pCause = ((usbEv & VMXDECK_USB_EVENT_DISCONNECTED) != 0U)
                                 ? "bus disconnect/suspend"
                                 : "DTR dropped";
        vmxDeckSystemDebugLog(
            pSys, "USB-C host closed/disconnected (%s) -> immediate link down",
            pCause
        );
        if (vmxDeckOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VMXDECK_OS_WAIT_FOREVER
            ))
        {
            if (vmxDeckClientProtoNotifyLinkDown(&pSys->core.proto, nowMs))
            {
                bLinkChanged = true;
            }
            vmxDeckOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }
    }

    if ((usbEv & VMXDECK_USB_EVENT_DTR_ASSERTED) != 0U)
    {
        vmxDeckSystemDebugLog(
            pSys,
            "USB-C host opened port (DTR asserted) -> immediate CLIENT_HELLO"
        );
        if (vmxDeckOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VMXDECK_OS_WAIT_FOREVER
            ))
        {
            if (vmxDeckClientProtoRequestHelloNow(&pSys->core.proto, nowMs))
            {
                bLinkChanged = true;
            }
            vmxDeckOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }
    }

    return bLinkChanged;
}

static void
s_drainRxBytes
(
    vmxDeckSystem_t *pSys,
    uint8_t         *pRxChunk,
    size_t           chunkCap,
    uint32_t         nowMs,
    bool            *pFullChanged,
    bool            *pPeakOnly
)
{
    /*
     * Drain all queued protocol bytes (USB-C CDC on USB-equipped hardware; UART
     * in emulator).
     */
    size_t bytesRead = s_linkRxRead(pSys, pRxChunk, chunkCap);
    while (bytesRead > 0U)
    {
        if (vmxDeckOsMutexLock(
                &pSys->os.api, pSys->os.pStateMutex, VMXDECK_OS_WAIT_FOREVER
            ))
        {
            uint32_t                 revBefore = pSys->core.audioState.revision;
            vmxDeckClientLinkState_t lsBefore  = pSys->core.proto.linkState;
            if (vmxDeckClientProtoFeedBytes(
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
            vmxDeckOsMutexUnlock(&pSys->os.api, pSys->os.pStateMutex);
        }
        bytesRead = s_linkRxRead(pSys, pRxChunk, chunkCap);
    }
}

static void
s_updateStatusLed
(
    vmxDeckSystem_t         *pSys,
    vmxDeckClientLinkState_t linkState,
    uint32_t                 nowMs,
    uint32_t                *pLastLedMs,
    bool                    *pLedBlink
)
{
    /* Status LED: solid ON when READY, 2 Hz blink while waiting. */
    if (linkState == VMXDECK_LINK_READY)
    {
        vmxDeckSystemSetStatusLed(pSys, true);
    }
    else if ((nowMs - *pLastLedMs) >= 500U)
    {
        *pLastLedMs = nowMs;
        *pLedBlink  = !(*pLedBlink);
        vmxDeckSystemSetStatusLed(pSys, *pLedBlink);
    }
}
