/**
 * @file system_context.c
 * @ingroup vmxdeck_client_firmware
 * @brief Board-agnostic wiring of `vmxDeckSystem_t` using `vmxDeckBoardGetConfig()`,
 *        `vmxdeck::client_hal`, and `vmxdeck::client_os` factories.
 *
 * Contains zero board-specific pinout headers, zero MCU vendor headers, and
 * zero RTOS kernel headers; reads all pin, clock, USB, and peripheral
 * descriptors from the active `VMXDECK_BOARD` package via `vmxDeckBoardGetConfig()`.
 */

/* ==== Application Includes ================================================ */
#include "system_context.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/wire_protocol/usb_identity.h>

/* ==== Standard Library Includes =========================================== */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

_Static_assert(
    VMXDECK_UART_TX_BUF_SIZE >= VMXDECK_MAX_ENCODED_FRAME_SIZE,
    "UART driver TX staging buffer must fit a full encoded VMX Deck "
    "frame"
);
_Static_assert(
    VMXDECK_USB_TX_BUF_SIZE >= VMXDECK_MAX_ENCODED_FRAME_SIZE,
    "USB driver TX staging buffer must fit a full encoded VMX Deck "
    "frame"
);
_Static_assert(
    (VMXDECK_BOARD_DISPLAY_HEIGHT % VMXDECK_BOARD_DISPLAY_STRIP_H) == 0U,
    "Board display height must be a whole number of strips"
);
_Static_assert(
    VMXDECK_BOARD_DISPLAY_STRIP_COUNT <= VMXDECK_UI_MAX_STRIPS,
    "Board display must fit one dirty bit per strip in a uint32_t"
);
_Static_assert(
    (VMXDECK_BOARD_DISPLAY_WIDTH >= VMXDECK_UI_MIN_WIDTH) &&
        (VMXDECK_BOARD_DISPLAY_HEIGHT >= VMXDECK_UI_MIN_HEIGHT),
    "Board display is smaller than the client_core UI layout supports"
);

/* ==== Forward Declarations ================================================ */

static bool s_linkTxAdapter(const uint8_t *pFrame, size_t len, void *pUserData);
static void s_onOsFatal(void *pCtx, const char *pReason);

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckSystemInitPreScheduler
(
    vmxDeckSystem_t *pSys
)
{
    if (pSys == NULL)
    {
        return false;
    }

    const vmxDeckBoardConfig_t *pBoard = vmxDeckBoardGetConfig();
    if (pBoard == NULL)
    {
        return false;
    }
    pSys->pBoard = pBoard;

    /* 1. System clock tree from active board configuration. */
    if (!vmxDeckHalSystemClockInit(&pBoard->clock))
    {
        return false;
    }

    /* Obtain the configured OS backend via the OS factory (e.g. FreeRTOS). */
    const vmxDeckOsConfig_t osCfg = {
        .preSchedNowMs   = vmxDeckHalSystemGetTickMs,
        .preSchedDelayMs = vmxDeckHalSystemDelayMs,
        .onFatal         = s_onOsFatal,
        .pFatalCtx       = pSys,
    };
    pSys->os.api = vmxDeckOsCreate(&osCfg);

    /* 2. Status LED driver (owns its GPIO HAL object internally). */
    const vmxDeckLedConfig_t ledCfg = {
        .pGpioCfg   = &pBoard->ledGpio,
        .bActiveLow = pBoard->bLedActiveLow,
        .bInitialOn = false,
    };
    if (!vmxDeckLedInit(&pSys->devices.statusLed, &ledCfg))
    {
        return false;
    }

    /* 3. Portable client core models (state, app, protocol engine). */
    pSys->core.display = (vmxDeckUiDisplaySpec_t){
        .width       = VMXDECK_BOARD_DISPLAY_WIDTH,
        .height      = VMXDECK_BOARD_DISPLAY_HEIGHT,
        .stripHeight = VMXDECK_BOARD_DISPLAY_STRIP_H,
    };
    if (!vmxDeckUiDisplaySpecIsValid(&pSys->core.display))
    {
        return false;
    }
    vmxDeckClientStateInit(&pSys->core.audioState);
    vmxDeckClientAppInit(&pSys->core.app);
    vmxDeckClientAppSetViewport(
        &pSys->core.app, vmxDeckUiMixerListRows(&pSys->core.display),
        vmxDeckUiFaderBankColumns(&pSys->core.display)
    );
    vmxDeckClientProtoInit(
        &pSys->core.proto, &pSys->core.audioState, s_linkTxAdapter, pSys
    );
    pSys->core.dirtyStrips = vmxDeckUiAllStripsMask(&pSys->core.display);

    /*
     * 4. System-wide OS synchronization primitives (device-private handles are
     *    owned by drivers).
     */
    pSys->os.pStateMutex = vmxDeckOsMutexCreate(&pSys->os.api);
    pSys->os.pInputQueue = vmxDeckOsQueueCreate(
        &pSys->os.api, VMXDECK_INPUT_QUEUE_LENGTH, sizeof(vmxDeckInputEvent_t)
    );
    if (pSys->os.pStateMutex == NULL || pSys->os.pInputQueue == NULL)
    {
        return false;
    }

    /*
     * 5. UART driver (owns its UART HAL object and private TX sync primitives
     *    internally).
     */
    const vmxDeckSerialUartConfig_t uartDrvCfg = {
        .pUartCfg      = &pBoard->uart,
        .os            = pSys->os.api,
        .pTxDoneSem    = NULL,
        .pTxMutex      = NULL,
        .pRxNotifyTask = NULL,
        .rxWakeByte    = VMXDECK_FRAME_DELIMITER,
    };
    if (!vmxDeckSerialUartInit(&pSys->devices.serialUart, &uartDrvCfg))
    {
        return false;
    }

    /*
     * 6. Navigation rotary encoder + pushbutton (owns its timer & GPIO HAL
     *    objects internally).
     */
    const vmxDeckEncoderConfig_t encNavDrvCfg = {
        .pTimerCfg        = &pBoard->encNavTimer,
        .pButtonCfg       = &pBoard->encNavButton,
        .countsPerDetent  = VMXDECK_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounceMs       = VMXDECK_BTN_DEFAULT_DEBOUNCE_MS,
        .longPressMs      = VMXDECK_BTN_DEFAULT_LONG_PRESS_MS,
        .bButtonActiveLow = pBoard->bEncNavActiveLow,
        .bEnableLongPress = true,
    };
    if (!vmxDeckEncoderInit(&pSys->devices.encNav, &encNavDrvCfg))
    {
        return false;
    }

    /*
     * 7. Volume rotary encoder + pushbutton (owns its timer & GPIO HAL objects
     *    internally).
     */
    const vmxDeckEncoderConfig_t encVolDrvCfg = {
        .pTimerCfg        = &pBoard->encVolTimer,
        .pButtonCfg       = &pBoard->encVolButton,
        .countsPerDetent  = VMXDECK_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounceMs       = VMXDECK_BTN_DEFAULT_DEBOUNCE_MS,
        .longPressMs      = VMXDECK_BTN_DEFAULT_LONG_PRESS_MS,
        .bButtonActiveLow = pBoard->bEncVolActiveLow,
        .bEnableLongPress = false,
    };
    return vmxDeckEncoderInit(&pSys->devices.encVol, &encVolDrvCfg);
}

bool
vmxDeckSystemStartUsb
(
    vmxDeckSystem_t *pSys,
    vmxDeckOsTask_t *pRxTask
)
{
    if (pSys == NULL || pSys->pBoard == NULL)
    {
        return false;
    }

    const vmxDeckSerialUsbConfig_t usbDrvCfg = {
        .pPcdCfg       = &pSys->pBoard->usbPcd,
        .os            = pSys->os.api,
        .pTxDoneSem    = NULL,
        .pTxMutex      = NULL,
        .pRxNotifyTask = pRxTask,
        .vid           = pSys->pBoard->usbVid,
        .pid           = pSys->pBoard->usbPid,
        .pManufacturer = VMXDECK_USB_MANUFACTURER_STR,
        .pProduct      = VMXDECK_USB_PRODUCT_STR,
        .pSerialPrefix = VMXDECK_USB_SERIAL_PREFIX_STR,
    };
    return vmxDeckSerialUsbInit(&pSys->devices.serialUsb, &usbDrvCfg);
}

bool
vmxDeckSystemInitDisplay
(
    vmxDeckSystem_t *pSys
)
{
    if (pSys == NULL || pSys->pBoard == NULL)
    {
        return false;
    }

    const vmxDeckBoardConfig_t *pBoard = pSys->pBoard;

    /* 1. Backlight PWM driver (owns its PWM HAL object internally). */
    const vmxDeckBacklightConfig_t blDrvCfg = {
        .pPwmCfg    = &pBoard->backlightPwm,
        .maxCompare = pBoard->backlightMaxCmp,
        .initialPct = pSys->core.app.settings.backlightPct,
        .bActiveLow = pBoard->bBacklightActiveLow,
    };
    if (!vmxDeckBacklightInit(&pSys->devices.backlight, &blDrvCfg))
    {
        return false;
    }

    /*
     * 2. ST7789VW display driver (owns its SPI+DMA and CS/DC/RST GPIO HAL
     *    objects internally).
     */
    const vmxDeckSt7789Config_t lcdDrvCfg = {
        .pSpiCfg     = &pBoard->lcdSpi,
        .pCsCfg      = &pBoard->lcdCs,
        .pDcCfg      = &pBoard->lcdDc,
        .pRstCfg     = &pBoard->lcdRst,
        .os          = pSys->os.api,
        .pDmaDoneSem = NULL,
        .orientation = pBoard->lcdOrientation,
        .pixelFormat = pBoard->lcdPixelFormat,
    };
    return vmxDeckSt7789Init(&pSys->devices.display, &lcdDrvCfg);
}

void
vmxDeckSystemSetStatusLed
(
    vmxDeckSystem_t *pSys,
    bool             bOn
)
{
    if (pSys == NULL)
    {
        return;
    }
    vmxDeckLedSet(&pSys->devices.statusLed, bOn);
}

void
vmxDeckSystemMarkDirtyStrips
(
    vmxDeckSystem_t *pSys,
    uint32_t         mask
)
{
    if (pSys == NULL || mask == 0U)
    {
        return;
    }
    vmxDeckOsEnterCritical(&pSys->os.api);
    pSys->core.dirtyStrips |= mask;
    vmxDeckOsExitCritical(&pSys->os.api);
    vmxDeckOsTaskNotifyGive(&pSys->os.api, pSys->os.pDisplayTask);
}

uint32_t
vmxDeckSystemTakeDirtyStrips
(
    vmxDeckSystem_t *pSys
)
{
    if (pSys == NULL)
    {
        return 0U;
    }
    vmxDeckOsEnterCritical(&pSys->os.api);
    uint32_t mask          = pSys->core.dirtyStrips;
    pSys->core.dirtyStrips = 0U;
    vmxDeckOsExitCritical(&pSys->os.api);
    return mask;
}

void
vmxDeckSystemRestoreDirtyStrips
(
    vmxDeckSystem_t *pSys,
    uint32_t         mask
)
{
    if (pSys == NULL || mask == 0U)
    {
        return;
    }
    vmxDeckOsEnterCritical(&pSys->os.api);
    pSys->core.dirtyStrips |= mask;
    vmxDeckOsExitCritical(&pSys->os.api);
}

uint32_t
vmxDeckSystemAllStrips
(
    const vmxDeckSystem_t *pSys
)
{
    return (pSys != NULL) ? vmxDeckUiAllStripsMask(&pSys->core.display) : 0U;
}

void
vmxDeckSystemDebugPutsPolling
(
    vmxDeckSystem_t *pSys,
    const char      *pMsg
)
{
    if (pSys == NULL || pMsg == NULL ||
        !vmxDeckSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        return;
    }
    vmxDeckSerialUartWritePollingStr(&pSys->devices.serialUart, pMsg);
}

void
vmxDeckSystemDebugLog
(
    vmxDeckSystem_t *pSys,
    const char      *pFmt,
    ...
)
{
    if (pSys == NULL || pFmt == NULL ||
        !vmxDeckSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        /*
         * In Renode emulation (no OTG_FS silicon), UART carries binary VMX Deck
         * frames.
         */
        return;
    }

    char     line[160];
    uint32_t ms = vmxDeckOsNowMs(&pSys->os.api);
    int      prefixLen =
        snprintf(line, sizeof(line), "[%lu ms][VMX Deck] ", (unsigned long)ms);
    if (prefixLen < 0)
    {
        return;
    }
    size_t pos = ((size_t)prefixLen < sizeof(line)) ? (size_t)prefixLen
                                                    : (sizeof(line) - 1U);

    va_list ap;
    va_start(ap, pFmt);
    int bodyLen = vsnprintf(&line[pos], sizeof(line) - pos, pFmt, ap);
    va_end(ap);
    if (bodyLen > 0)
    {
        pos += ((size_t)bodyLen < (sizeof(line) - pos))
                   ? (size_t)bodyLen
                   : (sizeof(line) - pos - 1U);
    }

    if ((pos + 2U) < sizeof(line))
    {
        line[pos++] = '\r';
        line[pos++] = '\n';
        line[pos]   = '\0';
    }
    else
    {
        line[sizeof(line) - 3U] = '\r';
        line[sizeof(line) - 2U] = '\n';
        line[sizeof(line) - 1U] = '\0';
    }

    vmxDeckSerialUartWriteStr(&pSys->devices.serialUart, line);
}

void
vmxDeckSystemFatalHalt
(
    vmxDeckSystem_t *pSys,
    const char      *pReason
)
{
    if (pReason != NULL)
    {
        vmxDeckSystemDebugPutsPolling(pSys, pReason);
    }
    vmxDeckSystemDebugPutsPolling(
        pSys, "\r\n[VMX Deck][FATAL] System halted\r\n"
    );
    vmxDeckHalSystemHalt();
}

/* ==== Static Function Implementations ===================================== */

static bool
s_linkTxAdapter
(
    const uint8_t *pFrame,
    size_t         len,
    void          *pUserData
)
{
    vmxDeckSystem_t *pSys = (vmxDeckSystem_t *)pUserData;
    if (pSys == NULL)
    {
        return false;
    }
    if (vmxDeckSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        /*
         * Production VMX Deck protocol runs exclusively over native USB-C CDC on
         * real silicon.
         */
        return vmxDeckSerialUsbWrite(&pSys->devices.serialUsb, pFrame, len);
    }
    /* Emulators without USB OTG FS silicon (e.g. Renode): use emulated UART. */
    return vmxDeckSerialUartWrite(&pSys->devices.serialUart, pFrame, len);
}

static void
s_onOsFatal
(
    void       *pCtx,
    const char *pReason
)
{
    vmxDeckSystemFatalHalt((vmxDeckSystem_t *)pCtx, pReason);
}
