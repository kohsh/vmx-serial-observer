/**
 * @file system_context.c
 * @ingroup vso_client_firmware
 * @brief Board-agnostic wiring of `vsoSystem_t` using `vsoBoardGetConfig()`,
 *        `vso::client_hal`, and `vso::client_os` factories.
 *
 * Contains zero board-specific pinout headers, zero MCU vendor headers, and
 * zero RTOS kernel headers; reads all pin, clock, USB, and peripheral
 * descriptors from the active `VSO_BOARD` package via `vsoBoardGetConfig()`.
 */

/* ==== Application Includes ================================================ */
#include "system_context.h"

/* ==== Library Includes ==================================================== */
#include <vso/wire_protocol/usb_identity.h>

/* ==== Standard Library Includes =========================================== */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

_Static_assert(
    VSO_UART_TX_BUF_SIZE >= VSO_MAX_ENCODED_FRAME_SIZE,
    "UART driver TX staging buffer must fit a full encoded VSO "
    "frame"
);
_Static_assert(
    VSO_USB_TX_BUF_SIZE >= VSO_MAX_ENCODED_FRAME_SIZE,
    "USB driver TX staging buffer must fit a full encoded VSO "
    "frame"
);
_Static_assert(
    (VSO_BOARD_DISPLAY_HEIGHT % VSO_BOARD_DISPLAY_STRIP_H) == 0U,
    "Board display height must be a whole number of strips"
);
_Static_assert(
    VSO_BOARD_DISPLAY_STRIP_COUNT <= VSO_UI_MAX_STRIPS,
    "Board display must fit one dirty bit per strip in a uint32_t"
);
_Static_assert(
    (VSO_BOARD_DISPLAY_WIDTH >= VSO_UI_MIN_WIDTH) &&
        (VSO_BOARD_DISPLAY_HEIGHT >= VSO_UI_MIN_HEIGHT),
    "Board display is smaller than the client_core UI layout supports"
);

/* ==== Forward Declarations ================================================ */

static bool s_linkTxAdapter(const uint8_t *pFrame, size_t len, void *pUserData);
static void s_onOsFatal(void *pCtx, const char *pReason);

/* ==== Public Function Implementations ===================================== */

bool
vsoSystemInitPreScheduler
(
    vsoSystem_t *pSys
)
{
    if (pSys == NULL)
    {
        return false;
    }

    const vsoBoardConfig_t *pBoard = vsoBoardGetConfig();
    if (pBoard == NULL)
    {
        return false;
    }
    pSys->pBoard = pBoard;

    /* 1. System clock tree from active board configuration. */
    if (!vsoHalSystemClockInit(&pBoard->clock))
    {
        return false;
    }

    /* Obtain the configured OS backend via the OS factory (e.g. FreeRTOS). */
    const vsoOsConfig_t osCfg = {
        .preSchedNowMs   = vsoHalSystemGetTickMs,
        .preSchedDelayMs = vsoHalSystemDelayMs,
        .onFatal         = s_onOsFatal,
        .pFatalCtx       = pSys,
    };
    pSys->os.api = vsoOsCreate(&osCfg);

    /* 2. Status LED driver (owns its GPIO HAL object internally). */
    const vsoLedConfig_t ledCfg = {
        .pGpioCfg   = &pBoard->ledGpio,
        .bActiveLow = pBoard->bLedActiveLow,
        .bInitialOn = false,
    };
    if (!vsoLedInit(&pSys->devices.statusLed, &ledCfg))
    {
        return false;
    }

    /* 3. Portable client core models (state, app, protocol engine). */
    pSys->core.display = (vsoUiDisplaySpec_t){
        .width       = VSO_BOARD_DISPLAY_WIDTH,
        .height      = VSO_BOARD_DISPLAY_HEIGHT,
        .stripHeight = VSO_BOARD_DISPLAY_STRIP_H,
    };
    if (!vsoUiDisplaySpecIsValid(&pSys->core.display))
    {
        return false;
    }
    vsoClientStateInit(&pSys->core.audioState);
    vsoClientAppInit(&pSys->core.app);
    vsoClientAppSetViewport(
        &pSys->core.app, vsoUiMixerListRows(&pSys->core.display),
        vsoUiFaderBankColumns(&pSys->core.display)
    );
    vsoClientProtoInit(
        &pSys->core.proto, &pSys->core.audioState, s_linkTxAdapter, pSys
    );
    pSys->core.dirtyStrips = vsoUiAllStripsMask(&pSys->core.display);

    /*
     * 4. System-wide OS synchronization primitives (device-private handles are
     *    owned by drivers).
     */
    pSys->os.pStateMutex = vsoOsMutexCreate(&pSys->os.api);
    pSys->os.pInputQueue = vsoOsQueueCreate(
        &pSys->os.api, VSO_INPUT_QUEUE_LENGTH, sizeof(vsoInputEvent_t)
    );
    if (pSys->os.pStateMutex == NULL || pSys->os.pInputQueue == NULL)
    {
        return false;
    }

    /*
     * 5. UART driver (owns its UART HAL object and private TX sync primitives
     *    internally).
     */
    const vsoSerialUartConfig_t uartDrvCfg = {
        .pUartCfg      = &pBoard->uart,
        .os            = pSys->os.api,
        .pTxDoneSem    = NULL,
        .pTxMutex      = NULL,
        .pRxNotifyTask = NULL,
        .rxWakeByte    = VSO_FRAME_DELIMITER,
    };
    if (!vsoSerialUartInit(&pSys->devices.serialUart, &uartDrvCfg))
    {
        return false;
    }

    /*
     * 6. Navigation rotary encoder + pushbutton (owns its timer & GPIO HAL
     *    objects internally).
     */
    const vsoEncoderConfig_t encNavDrvCfg = {
        .pTimerCfg        = &pBoard->encNavTimer,
        .pButtonCfg       = &pBoard->encNavButton,
        .countsPerDetent  = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounceMs       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .longPressMs      = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .bButtonActiveLow = pBoard->bEncNavActiveLow,
        .bEnableLongPress = true,
    };
    if (!vsoEncoderInit(&pSys->devices.encNav, &encNavDrvCfg))
    {
        return false;
    }

    /*
     * 7. Volume rotary encoder + pushbutton (owns its timer & GPIO HAL objects
     *    internally).
     */
    const vsoEncoderConfig_t encVolDrvCfg = {
        .pTimerCfg        = &pBoard->encVolTimer,
        .pButtonCfg       = &pBoard->encVolButton,
        .countsPerDetent  = VSO_ENC_DEFAULT_COUNTS_PER_DETENT,
        .debounceMs       = VSO_BTN_DEFAULT_DEBOUNCE_MS,
        .longPressMs      = VSO_BTN_DEFAULT_LONG_PRESS_MS,
        .bButtonActiveLow = pBoard->bEncVolActiveLow,
        .bEnableLongPress = false,
    };
    return vsoEncoderInit(&pSys->devices.encVol, &encVolDrvCfg);
}

bool
vsoSystemStartUsb
(
    vsoSystem_t *pSys,
    vsoOsTask_t *pRxTask
)
{
    if (pSys == NULL || pSys->pBoard == NULL)
    {
        return false;
    }

    const vsoSerialUsbConfig_t usbDrvCfg = {
        .pPcdCfg       = &pSys->pBoard->usbPcd,
        .os            = pSys->os.api,
        .pTxDoneSem    = NULL,
        .pTxMutex      = NULL,
        .pRxNotifyTask = pRxTask,
        .vid           = pSys->pBoard->usbVid,
        .pid           = pSys->pBoard->usbPid,
        .pManufacturer = VSO_USB_MANUFACTURER_STR,
        .pProduct      = VSO_USB_PRODUCT_STR,
        .pSerialPrefix = VSO_USB_SERIAL_PREFIX_STR,
    };
    return vsoSerialUsbInit(&pSys->devices.serialUsb, &usbDrvCfg);
}

bool
vsoSystemInitDisplay
(
    vsoSystem_t *pSys
)
{
    if (pSys == NULL || pSys->pBoard == NULL)
    {
        return false;
    }

    const vsoBoardConfig_t *pBoard = pSys->pBoard;

    /* 1. Backlight PWM driver (owns its PWM HAL object internally). */
    const vsoBacklightConfig_t blDrvCfg = {
        .pPwmCfg    = &pBoard->backlightPwm,
        .maxCompare = pBoard->backlightMaxCmp,
        .initialPct = pSys->core.app.settings.backlightPct,
        .bActiveLow = pBoard->bBacklightActiveLow,
    };
    if (!vsoBacklightInit(&pSys->devices.backlight, &blDrvCfg))
    {
        return false;
    }

    /*
     * 2. ST7789VW display driver (owns its SPI+DMA and CS/DC/RST GPIO HAL
     *    objects internally).
     */
    const vsoSt7789Config_t lcdDrvCfg = {
        .pSpiCfg     = &pBoard->lcdSpi,
        .pCsCfg      = &pBoard->lcdCs,
        .pDcCfg      = &pBoard->lcdDc,
        .pRstCfg     = &pBoard->lcdRst,
        .os          = pSys->os.api,
        .pDmaDoneSem = NULL,
        .orientation = pBoard->lcdOrientation,
        .pixelFormat = pBoard->lcdPixelFormat,
    };
    return vsoSt7789Init(&pSys->devices.display, &lcdDrvCfg);
}

void
vsoSystemSetStatusLed
(
    vsoSystem_t *pSys,
    bool         bOn
)
{
    if (pSys == NULL)
    {
        return;
    }
    vsoLedSet(&pSys->devices.statusLed, bOn);
}

void
vsoSystemMarkDirtyStrips
(
    vsoSystem_t *pSys,
    uint32_t     mask
)
{
    if (pSys == NULL || mask == 0U)
    {
        return;
    }
    vsoOsEnterCritical(&pSys->os.api);
    pSys->core.dirtyStrips |= mask;
    vsoOsExitCritical(&pSys->os.api);
    vsoOsTaskNotifyGive(&pSys->os.api, pSys->os.pDisplayTask);
}

uint32_t
vsoSystemTakeDirtyStrips
(
    vsoSystem_t *pSys
)
{
    if (pSys == NULL)
    {
        return 0U;
    }
    vsoOsEnterCritical(&pSys->os.api);
    uint32_t mask          = pSys->core.dirtyStrips;
    pSys->core.dirtyStrips = 0U;
    vsoOsExitCritical(&pSys->os.api);
    return mask;
}

void
vsoSystemRestoreDirtyStrips
(
    vsoSystem_t *pSys,
    uint32_t     mask
)
{
    if (pSys == NULL || mask == 0U)
    {
        return;
    }
    vsoOsEnterCritical(&pSys->os.api);
    pSys->core.dirtyStrips |= mask;
    vsoOsExitCritical(&pSys->os.api);
}

uint32_t
vsoSystemAllStrips
(
    const vsoSystem_t *pSys
)
{
    return (pSys != NULL) ? vsoUiAllStripsMask(&pSys->core.display) : 0U;
}

void
vsoSystemDebugPutsPolling
(
    vsoSystem_t *pSys,
    const char  *pMsg
)
{
    if (pSys == NULL || pMsg == NULL ||
        !vsoSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        return;
    }
    vsoSerialUartWritePollingStr(&pSys->devices.serialUart, pMsg);
}

void
vsoSystemDebugLog
(
    vsoSystem_t *pSys,
    const char  *pFmt,
    ...
)
{
    if (pSys == NULL || pFmt == NULL ||
        !vsoSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        /*
         * In Renode emulation (no OTG_FS silicon), UART carries binary VSO
         * frames.
         */
        return;
    }

    char     line[160];
    uint32_t ms = vsoOsNowMs(&pSys->os.api);
    int      prefixLen =
        snprintf(line, sizeof(line), "[%lu ms][VSO] ", (unsigned long)ms);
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

    vsoSerialUartWriteStr(&pSys->devices.serialUart, line);
}

void
vsoSystemFatalHalt
(
    vsoSystem_t *pSys,
    const char  *pReason
)
{
    if (pReason != NULL)
    {
        vsoSystemDebugPutsPolling(pSys, pReason);
    }
    vsoSystemDebugPutsPolling(pSys, "\r\n[VSO][FATAL] System halted\r\n");
    vsoHalSystemHalt();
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
    vsoSystem_t *pSys = (vsoSystem_t *)pUserData;
    if (pSys == NULL)
    {
        return false;
    }
    if (vsoSerialUsbIsPresent(&pSys->devices.serialUsb))
    {
        /*
         * Production VSO protocol runs exclusively over native USB-C CDC on
         * real silicon.
         */
        return vsoSerialUsbWrite(&pSys->devices.serialUsb, pFrame, len);
    }
    /* Emulators without USB OTG FS silicon (e.g. Renode): use emulated UART. */
    return vsoSerialUartWrite(&pSys->devices.serialUart, pFrame, len);
}

static void
s_onOsFatal
(
    void       *pCtx,
    const char *pReason
)
{
    vsoSystemFatalHalt((vsoSystem_t *)pCtx, pReason);
}
