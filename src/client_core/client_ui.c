/**
 * @file client_ui.c
 * @brief Lean C11 320x240 landscape UI renderer for all 5 VMX Serial Observer
 *        modes.
 */

/* ==== Application Includes ================================================ */

#include <vso/client_core/client_ui.h>

/* ==== Standard Library Includes =========================================== */

#include <stdio.h>
#include <string.h>

/* ==== Forward Declarations ================================================ */

static void        s_formatPercent(char *pBuf, size_t cap, uint8_t pct);
static const char *s_linkStateShort(vsoClientLinkState_t st);
static uint16_t    s_linkStateBg(vsoClientLinkState_t st);
static uint16_t    s_linkStateFg(vsoClientLinkState_t st);
static void        s_drawHeader(
    vsoGfx_t              *pGfx,
    const vsoClientApp_t  *pApp,
    const vsoClientDiag_t *pDiag
);
static void s_drawFooter(vsoGfx_t *pGfx, vsoAppMode_t mode);
static void s_drawWaitingOverlay(vsoGfx_t *pGfx, const vsoClientDiag_t *pDiag);
static void s_drawModeMixerList(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
);
static void s_drawModeFocusVu(vsoGfx_t *pGfx, const vsoClientState_t *pState);
static void s_drawModeFaderBank(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
);
static void s_drawModeSettings(vsoGfx_t *pGfx, const vsoClientApp_t *pApp);
static void s_drawDiagRow(
    vsoGfx_t   *pGfx,
    int32_t     row,
    const char *pKey,
    const char *pVal,
    uint16_t    valCol
);
static void s_drawDiagPageLink(vsoGfx_t *pGfx, const vsoClientDiag_t *pDiag);
static void s_drawDiagPageSystem(
    vsoGfx_t               *pGfx,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
);
static void s_drawModeDiagnostics(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
);
static void s_renderStripContents(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
);

/* ==== Public Function Implementations ===================================== */

uint8_t
vsoUiRender
(
    const vsoUiTarget_t    *pTarget,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag,
    uint16_t                dirtyStripsMask
)
{
    if ((pTarget == NULL) || (pTarget->pStripBufA == NULL) ||
        (pTarget->pFlushFn == NULL) || (pApp == NULL) || (pState == NULL))
    {
        return 0U;
    }

    vsoClientDiag_t zeroDiag;
    if (pDiag == NULL)
    {
        memset(&zeroDiag, 0, sizeof(zeroDiag));
        pDiag = &zeroDiag;
    }

    uint8_t rendered = 0U;
    for (uint8_t s = 0U; s < (uint8_t)VSO_UI_STRIP_COUNT; ++s)
    {
        if ((dirtyStripsMask & (uint16_t)(1U << s)) == 0U)
        {
            continue;
        }

        uint16_t *pBuf =
            (((rendered & 1U) != 0U) && (pTarget->pStripBufB != NULL))
                ? pTarget->pStripBufB
                : pTarget->pStripBufA;

        uint16_t y0 = (uint16_t)((uint16_t)s * VSO_UI_STRIP_H);
        uint16_t y1 = (uint16_t)(y0 + VSO_UI_STRIP_H - 1U);

        vsoGfx_t gfx;
        vsoGfxBeginStrip(&gfx, pBuf, VSO_UI_WIDTH, y0, VSO_UI_STRIP_H);
        s_renderStripContents(&gfx, pApp, pState, pDiag);

        pTarget->pFlushFn(
            0U, y0, (uint16_t)(VSO_UI_WIDTH - 1U), y1, pBuf, pTarget->pUserData
        );
        rendered++;
    }
    return rendered;
}

uint16_t
vsoUiPeakDirtyMask
(
    vsoAppMode_t mode
)
{
    switch (mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
            /* Strips 1..8 (y = 24..215) hold all 5 mixer rows. */
            return 0x01FEU;
        case VSO_APP_MODE_FOCUS_VU:
            /* Strips 6..7 (y = 144..191) hold the live peak meter bar. */
            return (uint16_t)((1U << 6U) | (1U << 7U));
        case VSO_APP_MODE_FADER_BANK:
            /* Strips 2..7 (y = 48..191) hold vertical VU meters. */
            return 0x00FCU;
        case VSO_APP_MODE_SETTINGS:
        case VSO_APP_MODE_DIAGNOSTICS:
        default: return 0U;
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_formatPercent
(
    char   *pBuf,
    size_t  cap,
    uint8_t pct
)
{
    (void)snprintf(pBuf, cap, "%3u%%", (unsigned)pct);
}

static const char *
s_linkStateShort
(
    vsoClientLinkState_t st
)
{
    switch (st)
    {
        case VSO_LINK_READY: return "SYNCED";
        case VSO_LINK_SYNCING: return "SYNC..";
        case VSO_LINK_HANDSHAKING: return "HELLO";
        case VSO_LINK_DISCONNECTED:
        default: return "OFFLINE";
    }
}

static uint16_t
s_linkStateBg
(
    vsoClientLinkState_t st
)
{
    switch (st)
    {
        case VSO_LINK_READY: return VSO_COL_GREEN_DARK;
        case VSO_LINK_SYNCING:
        case VSO_LINK_HANDSHAKING: return VSO_RGB565(120U, 68U, 8U);
        default: return VSO_COL_RED_DARK;
    }
}

static uint16_t
s_linkStateFg
(
    vsoClientLinkState_t st
)
{
    switch (st)
    {
        case VSO_LINK_READY: return VSO_COL_GREEN;
        case VSO_LINK_SYNCING:
        case VSO_LINK_HANDSHAKING: return VSO_COL_AMBER;
        default: return VSO_COL_RED;
    }
}

static void
s_drawHeader
(
    vsoGfx_t              *pGfx,
    const vsoClientApp_t  *pApp,
    const vsoClientDiag_t *pDiag
)
{
    vsoGfxFillRect(pGfx, 0, 0, (int32_t)VSO_UI_WIDTH, 23, VSO_COL_HEADER);
    vsoGfxFillRect(pGfx, 0, 23, (int32_t)VSO_UI_WIDTH, 1, VSO_COL_BORDER);

    vsoGfxDrawText(pGfx, 8, 5, "VMX", 3U, VSO_COL_CYAN, 2U);

    /* Mode pill. */
    vsoGfxFillRoundRect(pGfx, 54, 4, 86, 16, VSO_COL_CARD);
    vsoGfxDrawRect(pGfx, 54, 4, 86, 16, VSO_COL_CYAN);
    vsoGfxDrawText(
        pGfx, 60, 8, vsoAppModeName(pApp->mode), 12U, VSO_COL_TEXT, 1U
    );

    /* Mode index badge (e.g., 1/5). */
    char idxBuf[8];
    (void)snprintf(
        idxBuf, sizeof(idxBuf), "%u/%u", (unsigned)pApp->mode + 1U,
        (unsigned)VSO_APP_MODE_COUNT
    );
    vsoGfxDrawText(pGfx, 148, 8, idxBuf, 4U, VSO_COL_TEXT_DIM, 1U);

    /* Right-aligned link status pill. */
    vsoClientLinkState_t ls =
        (pDiag != NULL) ? pDiag->linkState : VSO_LINK_DISCONNECTED;
    vsoGfxFillRoundRect(pGfx, 254, 4, 58, 16, s_linkStateBg(ls));
    vsoGfxDrawText(
        pGfx, 262, 8, s_linkStateShort(ls), 7U, s_linkStateFg(ls), 1U
    );
}

static void
s_drawFooter
(
    vsoGfx_t    *pGfx,
    vsoAppMode_t mode
)
{
    vsoGfxFillRect(pGfx, 0, 216, (int32_t)VSO_UI_WIDTH, 1, VSO_COL_BORDER);
    vsoGfxFillRect(pGfx, 0, 217, (int32_t)VSO_UI_WIDTH, 23, VSO_COL_HEADER);

    const char *pHint = "K1:SEL/MODE   K2:VOL/MUTE   HOLD K1:SLEEP";
    if (mode == VSO_APP_MODE_SETTINGS)
    {
        pHint = "K1:ROW/MODE   K2:ADJUST/APPLY";
    }
    else if (mode == VSO_APP_MODE_DIAGNOSTICS)
    {
        pHint = "K1:PAGE/MODE  K2:PING";
    }
    vsoGfxDrawText(pGfx, 8, 224, pHint, 50U, VSO_COL_TEXT_DIM, 1U);
}

static void
s_drawWaitingOverlay
(
    vsoGfx_t              *pGfx,
    const vsoClientDiag_t *pDiag
)
{
    vsoGfxFillRoundRect(pGfx, 24, 64, 272, 112, VSO_COL_CARD);
    vsoGfxDrawRect(pGfx, 24, 64, 272, 112, VSO_COL_BORDER);

    vsoGfxDrawText(pGfx, 42, 82, "WAITING FOR HOST", 20U, VSO_COL_CYAN, 2U);

    vsoClientLinkState_t ls =
        (pDiag != NULL) ? pDiag->linkState : VSO_LINK_DISCONNECTED;
    char statusLine[40];
    (void)snprintf(
        statusLine, sizeof(statusLine), "Link: %s  (USB-C / UART)",
        s_linkStateShort(ls)
    );
    vsoGfxDrawText(pGfx, 42, 116, statusLine, 38U, VSO_COL_TEXT, 1U);
    vsoGfxDrawText(
        pGfx, 42, 134, "Sending CLIENT_HELLO every 1.0s...", 38U,
        VSO_COL_TEXT_DIM, 1U
    );
    vsoGfxDrawText(
        pGfx, 42, 154, "Push K1 for Settings or Diagnostics", 38U,
        VSO_COL_AMBER, 1U
    );
}

static void
s_drawModeMixerList
(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
)
{
    if (pState->itemCount == 0U)
    {
        vsoGfxDrawText(
            pGfx, 64, 110, "No audio endpoints yet", 32U, VSO_COL_TEXT_DIM, 1U
        );
        return;
    }

    const uint8_t visible = 5U;
    for (uint8_t row = 0U; row < visible; ++row)
    {
        uint8_t idx = (uint8_t)(pApp->listScrollTop + row);
        if (idx >= pState->itemCount)
        {
            break;
        }

        const vsoClientItemRef_t *pRef = &pState->items[idx];
        bool                      bSelected =
            pState->bHasSelection && (idx == pState->selectedIndex);

        const char *pName;
        vsoUq115_t  volume;
        vsoUq115_t  peak;
        vsoUq115_t  peakH;
        bool        bMuted;
        bool        bReadonly = false;
        bool        bIsDef    = false;

        if (pRef->bIsDevice)
        {
            const vsoClientDevice_t *pDev = &pState->devices[pRef->slot];
            pName                         = pDev->name;
            volume                        = pDev->volume;
            peak                          = pDev->peak;
            peakH                         = pDev->peakHold;
            bMuted                        = (pDev->bIsMuted != 0U);
            bIsDef                        = (pDev->bIsDefault != 0U);
        }
        else
        {
            const vsoClientSession_t *pSess = &pState->sessions[pRef->slot];
            pName                           = pSess->name;
            volume                          = pSess->volume;
            peak                            = pSess->peak;
            peakH                           = pSess->peakHold;
            bMuted                          = (pSess->bIsMuted != 0U);
            bReadonly =
                (pSess->controlCapability == (uint8_t)VSO_CONTROL_UNSUPPORTED);
        }

        int32_t ry = 28 + ((int32_t)row * 37);
        vsoGfxFillRoundRect(
            pGfx, 6, ry, 302, 34, bSelected ? VSO_COL_CARD_SEL : VSO_COL_CARD
        );
        vsoGfxDrawRect(
            pGfx, 6, ry, 302, 34, bSelected ? VSO_COL_CYAN : VSO_COL_BORDER
        );

        /* Left tag pill: [D*] / [D] / [S]. */
        const char *pTag = "S ";
        if (pRef->bIsDevice)
        {
            pTag = bIsDef ? "D*" : "D ";
        }
        uint16_t tagCol = pRef->bIsDevice ? VSO_COL_CYAN : VSO_COL_INDIGO;
        vsoGfxDrawText(pGfx, 12, ry + 5, pTag, 2U, tagCol, 1U);

        /* Name. */
        vsoGfxDrawText(
            pGfx, 30, ry + 5, pName, 34U,
            bSelected ? VSO_COL_WHITE : VSO_COL_TEXT, 1U
        );

        /* Right-aligned percentage or MUTE / RO indicator. */
        if (bReadonly)
        {
            vsoGfxDrawText(pGfx, 272, ry + 5, "READ", 4U, VSO_COL_TEXT_DIM, 1U);
        }
        else if (bMuted)
        {
            vsoGfxDrawText(pGfx, 272, ry + 5, "MUTE", 4U, VSO_COL_RED, 1U);
        }
        else
        {
            char pct[8];
            s_formatPercent(pct, sizeof(pct), vsoUq115ToPercent(volume));
            vsoGfxDrawText(pGfx, 272, ry + 5, pct, 4U, VSO_COL_TEXT, 1U);
        }

        /* Volume bar (288 px wide). */
        int32_t barX = 12;
        int32_t barW = 288;
        int32_t volW =
            (int32_t)(((uint32_t)vsoUq115Clamp(volume) * (uint32_t)barW) /
                      VSO_UQ1_15_ONE);
        uint16_t barCol = pRef->bIsDevice ? VSO_COL_CYAN : VSO_COL_INDIGO;
        if (bMuted)
        {
            barCol = VSO_COL_RED;
        }
        vsoGfxFillRect(pGfx, barX, ry + 16, barW, 7, VSO_COL_TRACK);
        if (volW > 0)
        {
            vsoGfxFillRect(pGfx, barX, ry + 16, volW, 7, barCol);
        }

        /* Live peak meter directly beneath volume bar. */
        vsoGfxDrawVuBarH(
            pGfx, barX, ry + 25, barW, 5, peak, peakH, VSO_COL_TRACK
        );
    }

    /* Scrollbar when itemCount > visible. */
    if (pState->itemCount > visible)
    {
        int32_t trackY = 28;
        int32_t trackH = 182;
        vsoGfxFillRect(pGfx, 312, trackY, 4, trackH, VSO_COL_TRACK);
        int32_t thumbH =
            (trackH * (int32_t)visible) / (int32_t)pState->itemCount;
        if (thumbH < 14)
        {
            thumbH = 14;
        }
        int32_t maxScroll = (int32_t)(pState->itemCount - visible);
        int32_t thumbY =
            trackY +
            (((trackH - thumbH) * (int32_t)pApp->listScrollTop) / maxScroll);
        vsoGfxFillRect(pGfx, 312, thumbY, 4, thumbH, VSO_COL_CYAN);
    }
}

static void
s_drawModeFocusVu
(
    vsoGfx_t               *pGfx,
    const vsoClientState_t *pState
)
{
    vsoClientItemRef_t ref;
    if (!vsoClientStateGetSelected(pState, &ref))
    {
        vsoGfxDrawText(
            pGfx, 80, 110, "No item selected", 24U, VSO_COL_TEXT_DIM, 1U
        );
        return;
    }

    const char *pName;
    const char *pSubtitle;
    vsoUq115_t  volume;
    vsoUq115_t  peak;
    vsoUq115_t  peakH;
    bool        bMuted;
    bool        bReadonly = false;
    uint16_t    accent    = VSO_COL_CYAN;

    if (ref.bIsDevice)
    {
        const vsoClientDevice_t *pDev = &pState->devices[ref.slot];
        pName                         = pDev->name;
        pSubtitle = (pDev->bIsDefault != 0U) ? "DEFAULT OUTPUT DEVICE"
                                             : "AUDIO OUTPUT DEVICE";
        volume    = pDev->volume;
        peak      = pDev->peak;
        peakH     = pDev->peakHold;
        bMuted    = (pDev->bIsMuted != 0U);
    }
    else
    {
        const vsoClientSession_t *pSess = &pState->sessions[ref.slot];
        pName                           = pSess->name;
        bReadonly =
            (pSess->controlCapability == (uint8_t)VSO_CONTROL_UNSUPPORTED);
        pSubtitle = bReadonly ? "AUDIO SESSION (READ-ONLY)" : "AUDIO SESSION";
        volume    = pSess->volume;
        peak      = pSess->peak;
        peakH     = pSess->peakHold;
        bMuted    = (pSess->bIsMuted != 0U);
        accent    = VSO_COL_INDIGO;
    }

    vsoGfxFillRoundRect(pGfx, 10, 30, 300, 180, VSO_COL_CARD);
    vsoGfxDrawRect(pGfx, 10, 30, 300, 180, bMuted ? VSO_COL_RED : accent);

    vsoGfxDrawText(pGfx, 20, 38, pSubtitle, 34U, accent, 1U);
    vsoGfxDrawText(pGfx, 20, 52, pName, 22U, VSO_COL_WHITE, 2U);

    /* Giant volume readout. */
    char pct[8];
    s_formatPercent(pct, sizeof(pct), vsoUq115ToPercent(volume));
    vsoGfxDrawText(
        pGfx, 20, 78, pct, 4U, bMuted ? VSO_COL_TEXT_DIM : VSO_COL_WHITE, 3U
    );

    if (bMuted)
    {
        vsoGfxFillRoundRect(pGfx, 198, 78, 100, 24, VSO_COL_RED_DARK);
        vsoGfxDrawRect(pGfx, 198, 78, 100, 24, VSO_COL_RED);
        vsoGfxDrawText(pGfx, 218, 83, "MUTED", 5U, VSO_COL_RED, 2U);
    }
    else if (bReadonly)
    {
        vsoGfxFillRoundRect(pGfx, 192, 78, 106, 24, VSO_COL_TRACK);
        vsoGfxDrawRect(pGfx, 192, 78, 106, 24, VSO_COL_BORDER);
        vsoGfxDrawText(pGfx, 204, 86, "READ-ONLY", 9U, VSO_COL_TEXT_DIM, 1U);
    }

    /* Thick volume bar. */
    vsoGfxDrawText(pGfx, 20, 112, "VOLUME", 6U, VSO_COL_TEXT_DIM, 1U);
    int32_t barW = 280;
    int32_t volW =
        (int32_t)(((uint32_t)vsoUq115Clamp(volume) * (uint32_t)barW) /
                  VSO_UQ1_15_ONE);
    vsoGfxFillRect(pGfx, 20, 123, barW, 18, VSO_COL_TRACK);
    if (volW > 0)
    {
        vsoGfxFillRect(pGfx, 20, 123, volW, 18, bMuted ? VSO_COL_RED : accent);
    }
    vsoGfxDrawRect(pGfx, 20, 123, barW, 18, VSO_COL_BORDER);

    /* Wide high-resolution live VU meter. */
    vsoGfxDrawText(pGfx, 20, 149, "PEAK METER", 10U, VSO_COL_TEXT_DIM, 1U);
    vsoGfxDrawVuBarH(pGfx, 20, 160, barW, 26, peak, peakH, VSO_COL_TRACK);
    vsoGfxDrawRect(pGfx, 20, 160, barW, 26, VSO_COL_BORDER);

    /* Scale markings. */
    vsoGfxDrawText(pGfx, 20, 192, "-inf", 4U, VSO_COL_TEXT_DIM, 1U);
    vsoGfxDrawText(pGfx, 110, 192, "-12dB", 5U, VSO_COL_TEXT_DIM, 1U);
    vsoGfxDrawText(pGfx, 204, 192, "-6dB", 4U, VSO_COL_AMBER, 1U);
    vsoGfxDrawText(pGfx, 276, 192, "0dB", 3U, VSO_COL_RED, 1U);
}

static void
s_drawModeFaderBank
(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
)
{
    if (pState->itemCount == 0U)
    {
        vsoGfxDrawText(
            pGfx, 64, 110, "No audio channels yet", 32U, VSO_COL_TEXT_DIM, 1U
        );
        return;
    }

    const uint8_t cols = 4U;
    for (uint8_t c = 0U; c < cols; ++c)
    {
        uint8_t idx = (uint8_t)(pApp->faderScrollLeft + c);
        if (idx >= pState->itemCount)
        {
            break;
        }

        const vsoClientItemRef_t *pRef = &pState->items[idx];
        bool                      bSelected =
            pState->bHasSelection && (idx == pState->selectedIndex);

        const char *pName;
        vsoUq115_t  volume;
        vsoUq115_t  peak;
        vsoUq115_t  peakH;
        bool        bMuted;

        if (pRef->bIsDevice)
        {
            const vsoClientDevice_t *pDev = &pState->devices[pRef->slot];
            pName                         = pDev->name;
            volume                        = pDev->volume;
            peak                          = pDev->peak;
            peakH                         = pDev->peakHold;
            bMuted                        = (pDev->bIsMuted != 0U);
        }
        else
        {
            const vsoClientSession_t *pSess = &pState->sessions[pRef->slot];
            pName                           = pSess->name;
            volume                          = pSess->volume;
            peak                            = pSess->peak;
            peakH                           = pSess->peakHold;
            bMuted                          = (pSess->bIsMuted != 0U);
        }

        int32_t cx = 8 + ((int32_t)c * 78);
        vsoGfxFillRoundRect(
            pGfx, cx, 28, 72, 184, bSelected ? VSO_COL_CARD_SEL : VSO_COL_CARD
        );
        vsoGfxDrawRect(
            pGfx, cx, 28, 72, 184, bSelected ? VSO_COL_CYAN : VSO_COL_BORDER
        );

        /* Top value / mute lamp. */
        if (bMuted)
        {
            vsoGfxFillRect(pGfx, cx + 10, 33, 52, 13, VSO_COL_RED_DARK);
            vsoGfxDrawText(pGfx, cx + 22, 36, "MUTE", 4U, VSO_COL_RED, 1U);
        }
        else
        {
            char pct[8];
            s_formatPercent(pct, sizeof(pct), vsoUq115ToPercent(volume));
            vsoGfxDrawText(pGfx, cx + 22, 36, pct, 4U, VSO_COL_TEXT, 1U);
        }

        /* Vertical volume fader track (left) + VU meter (right). */
        int32_t trkY = 52;
        int32_t trkH = 124;
        int32_t fillH =
            (int32_t)(((uint32_t)vsoUq115Clamp(volume) * (uint32_t)trkH) /
                      VSO_UQ1_15_ONE);
        uint16_t fillCol = pRef->bIsDevice ? VSO_COL_CYAN : VSO_COL_INDIGO;
        if (bMuted)
        {
            fillCol = VSO_COL_RED;
        }

        vsoGfxFillRect(pGfx, cx + 14, trkY, 20, trkH, VSO_COL_TRACK);
        if (fillH > 0)
        {
            vsoGfxFillRect(
                pGfx, cx + 14, trkY + trkH - fillH, 20, fillH, fillCol
            );
        }
        /* Fader cap thumb. */
        int32_t thumbY = trkY + trkH - fillH - 3;
        if (thumbY < trkY)
        {
            thumbY = trkY;
        }
        if (thumbY > (trkY + trkH - 6))
        {
            thumbY = trkY + trkH - 6;
        }
        vsoGfxFillRect(pGfx, cx + 11, thumbY, 26, 6, VSO_COL_WHITE);

        /* Vertical peak meter. */
        vsoGfxDrawVuBarV(
            pGfx, cx + 44, trkY, 14, trkH, peak, peakH, VSO_COL_TRACK
        );

        /* Channel tag & short label at bottom. */
        vsoGfxDrawText(
            pGfx, cx + 6, 184, pRef->bIsDevice ? "DEV" : "APP", 3U,
            pRef->bIsDevice ? VSO_COL_CYAN : VSO_COL_INDIGO, 1U
        );
        vsoGfxDrawText(pGfx, cx + 6, 196, pName, 10U, VSO_COL_TEXT, 1U);
    }
}

static void
s_drawModeSettings
(
    vsoGfx_t             *pGfx,
    const vsoClientApp_t *pApp
)
{
    static const char *const settingLabels[VSO_SETTING_COUNT] = {
        "Peak Meter Rate",
        "Volume Step Size",
        "LCD Backlight PWM",
        "Resync Host State",
    };

    char valBuf[24];
    for (uint8_t i = 0U; i < (uint8_t)VSO_SETTING_COUNT; ++i)
    {
        bool    bSelected = (pApp->settingsCursor == i);
        int32_t ry        = 32 + ((int32_t)i * 44);

        vsoGfxFillRoundRect(
            pGfx, 12, ry, 296, 38, bSelected ? VSO_COL_CARD_SEL : VSO_COL_CARD
        );
        vsoGfxDrawRect(
            pGfx, 12, ry, 296, 38, bSelected ? VSO_COL_CYAN : VSO_COL_BORDER
        );

        vsoGfxDrawText(
            pGfx, 22, ry + 15, settingLabels[i], 22U,
            bSelected ? VSO_COL_WHITE : VSO_COL_TEXT, 1U
        );

        switch ((vsoSettingItem_t)i)
        {
            case VSO_SETTING_PEAK_RATE:
            {
                uint16_t p = vsoClientAppPeakPeriodMs(pApp);
                if (p == 0U)
                {
                    (void)snprintf(valBuf, sizeof(valBuf), "<  OFF  >");
                }
                else
                {
                    (void)snprintf(
                        valBuf, sizeof(valBuf), "< %3u ms >", (unsigned)p
                    );
                }
                vsoGfxDrawText(
                    pGfx, 214, ry + 15, valBuf, 14U, VSO_COL_CYAN, 1U
                );
                break;
            }
            case VSO_SETTING_VOL_STEP:
                (void)snprintf(
                    valBuf, sizeof(valBuf), "<  %u%%  >",
                    (unsigned)vsoClientAppVolStepPct(pApp)
                );
                vsoGfxDrawText(
                    pGfx, 226, ry + 15, valBuf, 12U, VSO_COL_CYAN, 1U
                );
                break;

            case VSO_SETTING_BACKLIGHT:
            {
                uint8_t bl = pApp->settings.backlightPct;
                int32_t bw = (int32_t)(((uint32_t)bl * 64U) / 100U);
                vsoGfxFillRect(pGfx, 166, ry + 14, 64, 10, VSO_COL_TRACK);
                vsoGfxFillRect(pGfx, 166, ry + 14, bw, 10, VSO_COL_AMBER);
                (void)snprintf(valBuf, sizeof(valBuf), "%3u%%", (unsigned)bl);
                vsoGfxDrawText(
                    pGfx, 240, ry + 15, valBuf, 6U, VSO_COL_AMBER, 1U
                );
                break;
            }

            case VSO_SETTING_RESYNC:
                vsoGfxDrawText(
                    pGfx, 196, ry + 15, "[PUSH K2 SYNC]", 16U, VSO_COL_GREEN, 1U
                );
                break;

            default: break;
        }
    }
}

static void
s_drawDiagRow
(
    vsoGfx_t   *pGfx,
    int32_t     row,
    const char *pKey,
    const char *pVal,
    uint16_t    valCol
)
{
    int32_t y = 36 + (row * 21);
    vsoGfxDrawText(pGfx, 20, y, pKey, 20U, VSO_COL_TEXT_DIM, 1U);
    vsoGfxDrawText(pGfx, 152, y, pVal, 24U, valCol, 1U);
}

static void
s_drawDiagPageLink
(
    vsoGfx_t              *pGfx,
    const vsoClientDiag_t *pDiag
)
{
    char buf[32];

    s_drawDiagRow(
        pGfx, 0, "LINK STATE", s_linkStateShort(pDiag->linkState),
        s_linkStateFg(pDiag->linkState)
    );
    (void)snprintf(
        buf, sizeof(buf), "#%lu", (unsigned long)pDiag->sessionEpoch
    );
    s_drawDiagRow(pGfx, 1, "SESSION EPOCH", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u ms", (unsigned)pDiag->activePeakPeriodMs
    );
    s_drawDiagRow(pGfx, 2, "PEAK PERIOD", buf, VSO_COL_CYAN);

    (void)snprintf(buf, sizeof(buf), "%lu ms", (unsigned long)pDiag->lastRttMs);
    s_drawDiagRow(pGfx, 3, "PING RTT", buf, VSO_COL_GREEN);

    (void)snprintf(
        buf, sizeof(buf), "%lu / %lu", (unsigned long)pDiag->rxFrames,
        (unsigned long)pDiag->txFrames
    );
    s_drawDiagRow(pGfx, 4, "RX / TX FRAMES", buf, VSO_COL_TEXT);

    uint32_t wireErrs = pDiag->rxCrcErrors + pDiag->rxCobsErrors +
                        pDiag->rxLengthErrors + pDiag->rxOverflowErrors +
                        pDiag->rxDecodeErrors;
    (void)snprintf(
        buf, sizeof(buf), "%lu (CRC:%lu)", (unsigned long)wireErrs,
        (unsigned long)pDiag->rxCrcErrors
    );
    s_drawDiagRow(
        pGfx, 5, "WIRE ERRORS", buf,
        (wireErrs == 0U) ? VSO_COL_GREEN : VSO_COL_RED
    );

    (void)snprintf(
        buf, sizeof(buf), "%lu / %lu", (unsigned long)pDiag->acksOk,
        (unsigned long)pDiag->nacks
    );
    s_drawDiagRow(
        pGfx, 6, "ACKS / NACKS", buf,
        (pDiag->nacks == 0U) ? VSO_COL_TEXT : VSO_COL_AMBER
    );

    (void)snprintf(
        buf, sizeof(buf), "%lu   [PAGE 1/2]", (unsigned long)pDiag->reconnects
    );
    s_drawDiagRow(pGfx, 7, "RECONNECTS", buf, VSO_COL_TEXT_DIM);
}

static void
s_drawDiagPageSystem
(
    vsoGfx_t               *pGfx,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
)
{
    char buf[32];

    (void)snprintf(
        buf, sizeof(buf), "%lu B", (unsigned long)pDiag->rtosFreeHeapBytes
    );
    s_drawDiagRow(pGfx, 0, "RTOS FREE HEAP", buf, VSO_COL_GREEN);

    (void)snprintf(
        buf, sizeof(buf), "%lu B", (unsigned long)pDiag->rtosMinHeapBytes
    );
    s_drawDiagRow(pGfx, 1, "MIN FREE HEAP", buf, VSO_COL_CYAN);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosProtoStackHwm
    );
    s_drawDiagRow(pGfx, 2, "PROTO STACK HWM", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosInputStackHwm
    );
    s_drawDiagRow(pGfx, 3, "INPUT STACK HWM", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosDisplayStackHwm
    );
    s_drawDiagRow(pGfx, 4, "DISP STACK HWM", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u dev / %u sess", (unsigned)pState->deviceCount,
        (unsigned)pState->sessionCount
    );
    s_drawDiagRow(pGfx, 5, "AUDIO ITEMS", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%lu", (unsigned long)pState->completedSnapshots
    );
    s_drawDiagRow(pGfx, 6, "SNAPSHOTS", buf, VSO_COL_TEXT);

    const char *pBoard =
        ((pDiag->pBoardName != NULL) && (pDiag->pBoardName[0] != '\0'))
            ? pDiag->pBoardName
            : "Embedded";
    (void)snprintf(buf, sizeof(buf), "%s [2/2]", pBoard);
    s_drawDiagRow(pGfx, 7, "BOARD", buf, VSO_COL_TEXT_DIM);
}

static void
s_drawModeDiagnostics
(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
)
{
    vsoGfxFillRoundRect(pGfx, 10, 28, 300, 182, VSO_COL_CARD);
    vsoGfxDrawRect(pGfx, 10, 28, 300, 182, VSO_COL_BORDER);

    if (pApp->diagScroll == 0U)
    {
        s_drawDiagPageLink(pGfx, pDiag);
    }
    else
    {
        s_drawDiagPageSystem(pGfx, pState, pDiag);
    }
}

static void
s_renderStripContents
(
    vsoGfx_t               *pGfx,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
)
{
    if (pApp->bDisplaySleeping)
    {
        vsoGfxClear(pGfx, VSO_COL_BLACK);
        return;
    }

    vsoGfxClear(pGfx, VSO_COL_BG);

    if (pGfx->stripY == 0U)
    {
        s_drawHeader(pGfx, pApp, pDiag);
        return;
    }
    if (pGfx->stripY >= 216U)
    {
        s_drawFooter(pGfx, pApp->mode);
        return;
    }

    bool bReady = (pDiag != NULL) && (pDiag->linkState == VSO_LINK_READY);
    if (!bReady && (pApp->mode != VSO_APP_MODE_SETTINGS) &&
        (pApp->mode != VSO_APP_MODE_DIAGNOSTICS))
    {
        s_drawWaitingOverlay(pGfx, pDiag);
        return;
    }

    switch (pApp->mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
            s_drawModeMixerList(pGfx, pApp, pState);
            break;
        case VSO_APP_MODE_FOCUS_VU: s_drawModeFocusVu(pGfx, pState); break;
        case VSO_APP_MODE_FADER_BANK:
            s_drawModeFaderBank(pGfx, pApp, pState);
            break;
        case VSO_APP_MODE_SETTINGS: s_drawModeSettings(pGfx, pApp); break;
        case VSO_APP_MODE_DIAGNOSTICS:
            s_drawModeDiagnostics(pGfx, pApp, pState, pDiag);
            break;
        default: break;
    }
}
