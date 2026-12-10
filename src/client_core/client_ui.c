/**
 * @file client_ui.c
 * @brief Lean C11 UI renderer for all 5 VMX Serial Observer modes, laid out
 *        from a @ref vsoUiDisplaySpec_t.
 *
 * Every coordinate is derived from @ref vsoUiLayout_t, computed once per
 * render by `s_computeLayout()`. Elements keep fixed pixel sizes and are
 * anchored to the panel or body edges, so the 320x240 reference layout comes
 * out pixel-identical (pinned by `ClientUiGoldenTest`) while taller panels
 * gain Mixer List rows and wider ones Fader Bank columns.
 */

/* ==== Application Includes ================================================ */

#include <vso/client_core/client_ui.h>

/* ==== Standard Library Includes =========================================== */

#include <stdio.h>
#include <string.h>

/* ==== Defines ============================================================= */

/** Header band height (23 px fill + 1 px border). */
#define UI_HEADER_H (24)
/** Footer band height (1 px border + 23 px fill). */
#define UI_FOOTER_H (24)
/** Horizontal advance of one 1x glyph. */
#define UI_GLYPH_ADV (6)

#define UI_LIST_TOP_PAD (4)
#define UI_LIST_PITCH   (37)
#define UI_LIST_CARD_H  (34)

#define UI_FADER_X0     (8)
#define UI_FADER_PITCH  (78)
#define UI_FADER_CARD_W (72)

#define UI_FOCUS_CARD_H (180)

#define UI_OVERLAY_W      (272)
#define UI_OVERLAY_H      (112)
#define UI_OVERLAY_TEXT_W (210)

/* ==== Internal Types ====================================================== */

/** @brief Pixel layout derived from a @ref vsoUiDisplaySpec_t. */
typedef struct vsoUiLayout
{
    /** @brief Panel width. */
    int32_t width;
    /** @brief Top of the footer band (its border row). */
    int32_t footerY;
    /** @brief Top of the body between header and footer. */
    int32_t bodyY;
    /** @brief Body height. */
    int32_t bodyH;
    /** @brief Mixer List rows that fit in the body. */
    uint8_t listRows;
    /** @brief Fader Bank columns that fit across the panel. */
    uint8_t faderCols;
} vsoUiLayout_t;

/* ==== Forward Declarations ================================================ */

static void s_computeLayout(const vsoUiDisplaySpec_t *pSpec, vsoUiLayout_t *pL);
static size_t  s_charsFit(int32_t widthPx, int32_t advPx, size_t cap);
static int32_t s_minI32(int32_t a, int32_t b);
static uint32_t
s_stripsOverlapping(const vsoUiDisplaySpec_t *pSpec, int32_t y0, int32_t y1);

static void        s_formatPercent(char *pBuf, size_t cap, uint8_t pct);
static const char *s_linkStateShort(vsoClientLinkState_t st);
static uint16_t    s_linkStateBg(vsoClientLinkState_t st);
static uint16_t    s_linkStateFg(vsoClientLinkState_t st);
static void        s_drawHeader(
    vsoGfx_t              *pGfx,
    const vsoUiLayout_t   *pL,
    const vsoClientApp_t  *pApp,
    const vsoClientDiag_t *pDiag
);
static void
s_drawFooter(vsoGfx_t *pGfx, const vsoUiLayout_t *pL, vsoAppMode_t mode);
static void s_drawWaitingOverlay(
    vsoGfx_t              *pGfx,
    const vsoUiLayout_t   *pL,
    const vsoClientDiag_t *pDiag
);
static void s_drawEmptyHint(
    vsoGfx_t            *pGfx,
    const vsoUiLayout_t *pL,
    int32_t              blockW,
    const char          *pText
);
static void s_drawModeMixerList(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
);
static void s_drawModeFocusVu(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientState_t *pState
);
static void s_drawModeFaderBank(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
);
static void s_drawModeSettings(
    vsoGfx_t             *pGfx,
    const vsoUiLayout_t  *pL,
    const vsoClientApp_t *pApp
);
static void s_drawDiagRow(
    vsoGfx_t            *pGfx,
    const vsoUiLayout_t *pL,
    int32_t              row,
    const char          *pKey,
    const char          *pVal,
    uint16_t             valCol
);
static void s_drawDiagPageLink(
    vsoGfx_t              *pGfx,
    const vsoUiLayout_t   *pL,
    const vsoClientDiag_t *pDiag
);
static void s_drawDiagPageSystem(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
);
static void s_drawModeDiagnostics(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
);
static void s_renderStripContents(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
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
    uint32_t                dirtyStripsMask
)
{
    if ((pTarget == NULL) || (pTarget->pStripBufA == NULL) ||
        (pTarget->pFlushFn == NULL) || (pApp == NULL) || (pState == NULL) ||
        !vsoUiDisplaySpecIsValid(&pTarget->display))
    {
        return 0U;
    }

    vsoClientDiag_t zeroDiag;
    if (pDiag == NULL)
    {
        memset(&zeroDiag, 0, sizeof(zeroDiag));
        pDiag = &zeroDiag;
    }

    const vsoUiDisplaySpec_t *pSpec = &pTarget->display;
    vsoUiLayout_t             layout;
    s_computeLayout(pSpec, &layout);

    const uint8_t stripCount = vsoUiStripCount(pSpec);
    uint8_t       rendered   = 0U;
    for (uint8_t s = 0U; s < stripCount; ++s)
    {
        if ((dirtyStripsMask & ((uint32_t)1U << s)) == 0U)
        {
            continue;
        }

        uint16_t *pBuf =
            (((rendered & 1U) != 0U) && (pTarget->pStripBufB != NULL))
                ? pTarget->pStripBufB
                : pTarget->pStripBufA;

        uint16_t y0 = (uint16_t)((uint16_t)s * pSpec->stripHeight);
        uint16_t y1 = (uint16_t)(y0 + pSpec->stripHeight - 1U);

        vsoGfx_t gfx;
        vsoGfxBeginStrip(&gfx, pBuf, pSpec->width, y0, pSpec->stripHeight);
        s_renderStripContents(&gfx, &layout, pApp, pState, pDiag);

        pTarget->pFlushFn(
            0U, y0, (uint16_t)(pSpec->width - 1U), y1, pBuf, pTarget->pUserData
        );
        rendered++;
    }
    return rendered;
}

uint32_t
vsoUiPeakDirtyMask
(
    vsoAppMode_t              mode,
    const vsoUiDisplaySpec_t *pSpec
)
{
    if (!vsoUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }

    vsoUiLayout_t layout;
    s_computeLayout(pSpec, &layout);

    switch (mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
        {
            /* Every visible row carries a live peak meter. */
            const int32_t top = layout.bodyY + UI_LIST_TOP_PAD;
            return s_stripsOverlapping(
                pSpec, top,
                top + ((int32_t)layout.listRows * UI_LIST_PITCH) -
                    (UI_LIST_PITCH - UI_LIST_CARD_H)
            );
        }
        case VSO_APP_MODE_FOCUS_VU:
        {
            /* The wide peak meter only. */
            const int32_t cardY =
                layout.bodyY + ((layout.bodyH - UI_FOCUS_CARD_H) / 2);
            return s_stripsOverlapping(pSpec, cardY + 130, cardY + 156);
        }
        case VSO_APP_MODE_FADER_BANK:
        {
            /* The vertical fader tracks and meters. */
            const int32_t trackY = layout.bodyY + 4 + 24;
            const int32_t trackH = layout.bodyH - 8 - 60;
            return s_stripsOverlapping(pSpec, trackY, trackY + trackH);
        }
        case VSO_APP_MODE_SETTINGS:
        case VSO_APP_MODE_DIAGNOSTICS:
        default: return 0U;
    }
}

bool
vsoUiDisplaySpecIsValid
(
    const vsoUiDisplaySpec_t *pSpec
)
{
    if ((pSpec == NULL) || (pSpec->stripHeight == 0U) ||
        (pSpec->width < VSO_UI_MIN_WIDTH) ||
        (pSpec->height < VSO_UI_MIN_HEIGHT) ||
        (pSpec->width > VSO_UI_MAX_DIMENSION) ||
        (pSpec->height > VSO_UI_MAX_DIMENSION))
    {
        return false;
    }
    return ((pSpec->height % pSpec->stripHeight) == 0U) &&
           ((pSpec->height / pSpec->stripHeight) <= VSO_UI_MAX_STRIPS);
}

uint8_t
vsoUiStripCount
(
    const vsoUiDisplaySpec_t *pSpec
)
{
    if (!vsoUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }
    return (uint8_t)(pSpec->height / pSpec->stripHeight);
}

uint32_t
vsoUiAllStripsMask
(
    const vsoUiDisplaySpec_t *pSpec
)
{
    const uint8_t count = vsoUiStripCount(pSpec);
    if (count >= VSO_UI_MAX_STRIPS)
    {
        return UINT32_MAX;
    }
    return ((uint32_t)1U << count) - 1U;
}

uint8_t
vsoUiMixerListRows
(
    const vsoUiDisplaySpec_t *pSpec
)
{
    if (!vsoUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }
    vsoUiLayout_t layout;
    s_computeLayout(pSpec, &layout);
    return layout.listRows;
}

uint8_t
vsoUiFaderBankColumns
(
    const vsoUiDisplaySpec_t *pSpec
)
{
    if (!vsoUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }
    vsoUiLayout_t layout;
    s_computeLayout(pSpec, &layout);
    return layout.faderCols;
}

/* ==== Static Function Implementations ===================================== */

static void
s_computeLayout
(
    const vsoUiDisplaySpec_t *pSpec,
    vsoUiLayout_t            *pL
)
{
    pL->width   = (int32_t)pSpec->width;
    pL->footerY = (int32_t)pSpec->height - UI_FOOTER_H;
    pL->bodyY   = UI_HEADER_H;
    pL->bodyH   = pL->footerY - pL->bodyY;

    pL->listRows  = (uint8_t)(((pL->bodyH - UI_LIST_TOP_PAD - UI_LIST_CARD_H) /
                               UI_LIST_PITCH) +
                              1);
    pL->faderCols = (uint8_t)(((pL->width - UI_FADER_X0 - UI_FADER_CARD_W) /
                               UI_FADER_PITCH) +
                              1);
}

static size_t
s_charsFit
(
    int32_t widthPx,
    int32_t advPx,
    size_t  cap
)
{
    /* vsoGfxDrawText() treats 0 as "no limit", so never return it. */
    int32_t n = widthPx / advPx;
    if (n < 1)
    {
        n = 1;
    }
    return ((size_t)n < cap) ? (size_t)n : cap;
}

static int32_t
s_minI32
(
    int32_t a,
    int32_t b
)
{
    return (a < b) ? a : b;
}

static uint32_t
s_stripsOverlapping
(
    const vsoUiDisplaySpec_t *pSpec,
    int32_t                   y0,
    int32_t                   y1
)
{
    const int32_t stripH = (int32_t)pSpec->stripHeight;
    const uint8_t count  = vsoUiStripCount(pSpec);
    uint32_t      mask   = 0U;
    for (uint8_t s = 0U; s < count; ++s)
    {
        const int32_t top = (int32_t)s * stripH;
        if ((top < y1) && ((top + stripH) > y0))
        {
            mask |= (uint32_t)1U << s;
        }
    }
    return mask;
}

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
    const vsoUiLayout_t   *pL,
    const vsoClientApp_t  *pApp,
    const vsoClientDiag_t *pDiag
)
{
    vsoGfxFillRect(pGfx, 0, 0, pL->width, UI_HEADER_H - 1, VSO_COL_HEADER);
    vsoGfxFillRect(pGfx, 0, UI_HEADER_H - 1, pL->width, 1, VSO_COL_BORDER);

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
    vsoGfxFillRoundRect(pGfx, pL->width - 66, 4, 58, 16, s_linkStateBg(ls));
    vsoGfxDrawText(
        pGfx, pL->width - 58, 8, s_linkStateShort(ls), 7U, s_linkStateFg(ls), 1U
    );
}

static void
s_drawFooter
(
    vsoGfx_t            *pGfx,
    const vsoUiLayout_t *pL,
    vsoAppMode_t         mode
)
{
    vsoGfxFillRect(pGfx, 0, pL->footerY, pL->width, 1, VSO_COL_BORDER);
    vsoGfxFillRect(
        pGfx, 0, pL->footerY + 1, pL->width, UI_FOOTER_H - 1, VSO_COL_HEADER
    );

    const char *pHint = "K1:SEL/MODE   K2:VOL/MUTE   HOLD K1:SLEEP";
    if (mode == VSO_APP_MODE_SETTINGS)
    {
        pHint = "K1:ROW/MODE   K2:ADJUST/APPLY";
    }
    else if (mode == VSO_APP_MODE_DIAGNOSTICS)
    {
        pHint = "K1:PAGE/MODE  K2:PING";
    }
    vsoGfxDrawText(
        pGfx, 8, pL->footerY + 8, pHint,
        s_charsFit(pL->width - 16, UI_GLYPH_ADV, 50U), VSO_COL_TEXT_DIM, 1U
    );
}

static void
s_drawWaitingOverlay
(
    vsoGfx_t              *pGfx,
    const vsoUiLayout_t   *pL,
    const vsoClientDiag_t *pDiag
)
{
    /* Fixed-size card centred in the body, narrowed on small panels. */
    const int32_t ow = s_minI32(UI_OVERLAY_W, pL->width - 16);
    const int32_t ox = (pL->width - ow) / 2;
    const int32_t oy = pL->bodyY + ((pL->bodyH - UI_OVERLAY_H) / 2);
    const int32_t tx = ox + s_minI32(18, (ow - UI_OVERLAY_TEXT_W) / 2);

    vsoGfxFillRoundRect(pGfx, ox, oy, ow, UI_OVERLAY_H, VSO_COL_CARD);
    vsoGfxDrawRect(pGfx, ox, oy, ow, UI_OVERLAY_H, VSO_COL_BORDER);

    vsoGfxDrawText(
        pGfx, tx, oy + 18, "WAITING FOR HOST", 20U, VSO_COL_CYAN, 2U
    );

    vsoClientLinkState_t ls =
        (pDiag != NULL) ? pDiag->linkState : VSO_LINK_DISCONNECTED;
    char statusLine[40];
    (void)snprintf(
        statusLine, sizeof(statusLine), "Link: %s  (USB-C / UART)",
        s_linkStateShort(ls)
    );
    vsoGfxDrawText(pGfx, tx, oy + 52, statusLine, 38U, VSO_COL_TEXT, 1U);
    vsoGfxDrawText(
        pGfx, tx, oy + 70, "Sending CLIENT_HELLO every 1.0s...", 38U,
        VSO_COL_TEXT_DIM, 1U
    );
    vsoGfxDrawText(
        pGfx, tx, oy + 90, "Push K1 for Settings or Diagnostics", 38U,
        VSO_COL_AMBER, 1U
    );
}

static void
s_drawEmptyHint
(
    vsoGfx_t            *pGfx,
    const vsoUiLayout_t *pL,
    int32_t              blockW,
    const char          *pText
)
{
    /* Centres a blockW-wide text block slightly above the body's middle. */
    vsoGfxDrawText(
        pGfx, (pL->width - blockW) / 2, pL->bodyY + (pL->bodyH / 2) - 10, pText,
        32U, VSO_COL_TEXT_DIM, 1U
    );
}

static void
s_drawModeMixerList
(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
)
{
    if (pState->itemCount == 0U)
    {
        s_drawEmptyHint(pGfx, pL, 192, "No audio endpoints yet");
        return;
    }

    const uint8_t visible   = pL->listRows;
    const int32_t listTop   = pL->bodyY + UI_LIST_TOP_PAD;
    const int32_t cardW     = pL->width - 18;
    const int32_t valueX    = pL->width - 48;
    const size_t  nameChars = s_charsFit(pL->width - 116, UI_GLYPH_ADV, 255U);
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

        int32_t ry = listTop + ((int32_t)row * UI_LIST_PITCH);
        vsoGfxFillRoundRect(
            pGfx, 6, ry, cardW, UI_LIST_CARD_H,
            bSelected ? VSO_COL_CARD_SEL : VSO_COL_CARD
        );
        vsoGfxDrawRect(
            pGfx, 6, ry, cardW, UI_LIST_CARD_H,
            bSelected ? VSO_COL_CYAN : VSO_COL_BORDER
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
            pGfx, 30, ry + 5, pName, nameChars,
            bSelected ? VSO_COL_WHITE : VSO_COL_TEXT, 1U
        );

        /* Right-aligned percentage or MUTE / RO indicator. */
        if (bReadonly)
        {
            vsoGfxDrawText(
                pGfx, valueX, ry + 5, "READ", 4U, VSO_COL_TEXT_DIM, 1U
            );
        }
        else if (bMuted)
        {
            vsoGfxDrawText(pGfx, valueX, ry + 5, "MUTE", 4U, VSO_COL_RED, 1U);
        }
        else
        {
            char pct[8];
            s_formatPercent(pct, sizeof(pct), vsoUq115ToPercent(volume));
            vsoGfxDrawText(pGfx, valueX, ry + 5, pct, 4U, VSO_COL_TEXT, 1U);
        }

        /* Volume bar across the card. */
        int32_t barX = 12;
        int32_t barW = pL->width - 32;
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
        int32_t trackX = pL->width - 8;
        int32_t trackY = listTop;
        int32_t trackH = ((int32_t)visible * UI_LIST_PITCH) -
                         (UI_LIST_PITCH - UI_LIST_CARD_H);
        vsoGfxFillRect(pGfx, trackX, trackY, 4, trackH, VSO_COL_TRACK);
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
        vsoGfxFillRect(pGfx, trackX, thumbY, 4, thumbH, VSO_COL_CYAN);
    }
}

static void
s_drawModeFocusVu
(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientState_t *pState
)
{
    vsoClientItemRef_t ref;
    if (!vsoClientStateGetSelected(pState, &ref))
    {
        s_drawEmptyHint(pGfx, pL, 160, "No item selected");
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

    /* Fixed-height card centred in the body, full width. */
    const int32_t w  = pL->width;
    const int32_t cy = pL->bodyY + ((pL->bodyH - UI_FOCUS_CARD_H) / 2);

    vsoGfxFillRoundRect(pGfx, 10, cy, w - 20, UI_FOCUS_CARD_H, VSO_COL_CARD);
    vsoGfxDrawRect(
        pGfx, 10, cy, w - 20, UI_FOCUS_CARD_H, bMuted ? VSO_COL_RED : accent
    );

    vsoGfxDrawText(
        pGfx, 20, cy + 8, pSubtitle, s_charsFit(w - 116, UI_GLYPH_ADV, 255U),
        accent, 1U
    );
    vsoGfxDrawText(
        pGfx, 20, cy + 22, pName, s_charsFit(w - 56, 2 * UI_GLYPH_ADV, 255U),
        VSO_COL_WHITE, 2U
    );

    /* Giant volume readout. */
    char pct[8];
    s_formatPercent(pct, sizeof(pct), vsoUq115ToPercent(volume));
    vsoGfxDrawText(
        pGfx, 20, cy + 48, pct, 4U, bMuted ? VSO_COL_TEXT_DIM : VSO_COL_WHITE,
        3U
    );

    if (bMuted)
    {
        vsoGfxFillRoundRect(pGfx, w - 122, cy + 48, 100, 24, VSO_COL_RED_DARK);
        vsoGfxDrawRect(pGfx, w - 122, cy + 48, 100, 24, VSO_COL_RED);
        vsoGfxDrawText(pGfx, w - 102, cy + 53, "MUTED", 5U, VSO_COL_RED, 2U);
    }
    else if (bReadonly)
    {
        vsoGfxFillRoundRect(pGfx, w - 128, cy + 48, 106, 24, VSO_COL_TRACK);
        vsoGfxDrawRect(pGfx, w - 128, cy + 48, 106, 24, VSO_COL_BORDER);
        vsoGfxDrawText(
            pGfx, w - 116, cy + 56, "READ-ONLY", 9U, VSO_COL_TEXT_DIM, 1U
        );
    }

    /* Thick volume bar. */
    vsoGfxDrawText(pGfx, 20, cy + 82, "VOLUME", 6U, VSO_COL_TEXT_DIM, 1U);
    int32_t barW = w - 40;
    int32_t volW =
        (int32_t)(((uint32_t)vsoUq115Clamp(volume) * (uint32_t)barW) /
                  VSO_UQ1_15_ONE);
    vsoGfxFillRect(pGfx, 20, cy + 93, barW, 18, VSO_COL_TRACK);
    if (volW > 0)
    {
        vsoGfxFillRect(
            pGfx, 20, cy + 93, volW, 18, bMuted ? VSO_COL_RED : accent
        );
    }
    vsoGfxDrawRect(pGfx, 20, cy + 93, barW, 18, VSO_COL_BORDER);

    /* Wide high-resolution live VU meter. */
    vsoGfxDrawText(pGfx, 20, cy + 119, "PEAK METER", 10U, VSO_COL_TEXT_DIM, 1U);
    vsoGfxDrawVuBarH(pGfx, 20, cy + 130, barW, 26, peak, peakH, VSO_COL_TRACK);
    vsoGfxDrawRect(pGfx, 20, cy + 130, barW, 26, VSO_COL_BORDER);

    /* Scale markings, placed at fixed fractions of the meter (x/280). */
    const int32_t scaleY = cy + 162;
    vsoGfxDrawText(pGfx, 20, scaleY, "-inf", 4U, VSO_COL_TEXT_DIM, 1U);
    vsoGfxDrawText(
        pGfx, 20 + ((barW * 90) / 280), scaleY, "-12dB", 5U, VSO_COL_TEXT_DIM,
        1U
    );
    vsoGfxDrawText(
        pGfx, 20 + ((barW * 184) / 280), scaleY, "-6dB", 4U, VSO_COL_AMBER, 1U
    );
    vsoGfxDrawText(pGfx, 20 + barW - 24, scaleY, "0dB", 3U, VSO_COL_RED, 1U);
}

static void
s_drawModeFaderBank
(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState
)
{
    if (pState->itemCount == 0U)
    {
        s_drawEmptyHint(pGfx, pL, 192, "No audio channels yet");
        return;
    }

    /* Fixed-width columns; the card and track stretch with the body. */
    const uint8_t cols  = pL->faderCols;
    const int32_t cardY = pL->bodyY + 4;
    const int32_t cardH = pL->bodyH - 8;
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

        int32_t cx = UI_FADER_X0 + ((int32_t)c * UI_FADER_PITCH);
        vsoGfxFillRoundRect(
            pGfx, cx, cardY, UI_FADER_CARD_W, cardH,
            bSelected ? VSO_COL_CARD_SEL : VSO_COL_CARD
        );
        vsoGfxDrawRect(
            pGfx, cx, cardY, UI_FADER_CARD_W, cardH,
            bSelected ? VSO_COL_CYAN : VSO_COL_BORDER
        );

        /* Top value / mute lamp. */
        if (bMuted)
        {
            vsoGfxFillRect(pGfx, cx + 10, cardY + 5, 52, 13, VSO_COL_RED_DARK);
            vsoGfxDrawText(
                pGfx, cx + 22, cardY + 8, "MUTE", 4U, VSO_COL_RED, 1U
            );
        }
        else
        {
            char pct[8];
            s_formatPercent(pct, sizeof(pct), vsoUq115ToPercent(volume));
            vsoGfxDrawText(pGfx, cx + 22, cardY + 8, pct, 4U, VSO_COL_TEXT, 1U);
        }

        /* Vertical volume fader track (left) + VU meter (right). */
        int32_t trkY = cardY + 24;
        int32_t trkH = cardH - 60;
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
        const int32_t cardBottom = cardY + cardH;
        vsoGfxDrawText(
            pGfx, cx + 6, cardBottom - 28, pRef->bIsDevice ? "DEV" : "APP", 3U,
            pRef->bIsDevice ? VSO_COL_CYAN : VSO_COL_INDIGO, 1U
        );
        vsoGfxDrawText(
            pGfx, cx + 6, cardBottom - 16, pName, 10U, VSO_COL_TEXT, 1U
        );
    }
}

static void
s_drawModeSettings
(
    vsoGfx_t             *pGfx,
    const vsoUiLayout_t  *pL,
    const vsoClientApp_t *pApp
)
{
    static const char *const settingLabels[VSO_SETTING_COUNT] = {
        "Peak Meter Rate",
        "Volume Step Size",
        "LCD Backlight PWM",
        "Resync Host State",
    };

    /* Values are right-anchored; labels shrink to stay clear of them. */
    const int32_t w                         = pL->width;
    const int32_t valueX[VSO_SETTING_COUNT] = {
        w - 106, /* VSO_SETTING_PEAK_RATE */
        w - 94,  /* VSO_SETTING_VOL_STEP */
        w - 154, /* VSO_SETTING_BACKLIGHT (bar start) */
        w - 124, /* VSO_SETTING_RESYNC */
    };

    char valBuf[24];
    for (uint8_t i = 0U; i < (uint8_t)VSO_SETTING_COUNT; ++i)
    {
        bool    bSelected = (pApp->settingsCursor == i);
        int32_t ry        = pL->bodyY + 8 + ((int32_t)i * 44);
        int32_t vx        = valueX[i];

        vsoGfxFillRoundRect(
            pGfx, 12, ry, w - 24, 38,
            bSelected ? VSO_COL_CARD_SEL : VSO_COL_CARD
        );
        vsoGfxDrawRect(
            pGfx, 12, ry, w - 24, 38, bSelected ? VSO_COL_CYAN : VSO_COL_BORDER
        );

        vsoGfxDrawText(
            pGfx, 22, ry + 15, settingLabels[i],
            s_charsFit(vx - 26, UI_GLYPH_ADV, 22U),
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
                    pGfx, vx, ry + 15, valBuf, 14U, VSO_COL_CYAN, 1U
                );
                break;
            }
            case VSO_SETTING_VOL_STEP:
                (void)snprintf(
                    valBuf, sizeof(valBuf), "<  %u%%  >",
                    (unsigned)vsoClientAppVolStepPct(pApp)
                );
                vsoGfxDrawText(
                    pGfx, vx, ry + 15, valBuf, 12U, VSO_COL_CYAN, 1U
                );
                break;

            case VSO_SETTING_BACKLIGHT:
            {
                uint8_t bl = pApp->settings.backlightPct;
                int32_t bw = (int32_t)(((uint32_t)bl * 64U) / 100U);
                vsoGfxFillRect(pGfx, vx, ry + 14, 64, 10, VSO_COL_TRACK);
                vsoGfxFillRect(pGfx, vx, ry + 14, bw, 10, VSO_COL_AMBER);
                (void)snprintf(valBuf, sizeof(valBuf), "%3u%%", (unsigned)bl);
                vsoGfxDrawText(
                    pGfx, vx + 74, ry + 15, valBuf, 6U, VSO_COL_AMBER, 1U
                );
                break;
            }

            case VSO_SETTING_RESYNC:
                vsoGfxDrawText(
                    pGfx, vx, ry + 15, "[PUSH K2 SYNC]", 16U, VSO_COL_GREEN, 1U
                );
                break;

            default: break;
        }
    }
}

static void
s_drawDiagRow
(
    vsoGfx_t            *pGfx,
    const vsoUiLayout_t *pL,
    int32_t              row,
    const char          *pKey,
    const char          *pVal,
    uint16_t             valCol
)
{
    int32_t y = pL->bodyY + 12 + (row * 21);
    vsoGfxDrawText(pGfx, 20, y, pKey, 20U, VSO_COL_TEXT_DIM, 1U);
    vsoGfxDrawText(
        pGfx, 152, y, pVal, s_charsFit(pL->width - 176, UI_GLYPH_ADV, 24U),
        valCol, 1U
    );
}

static void
s_drawDiagPageLink
(
    vsoGfx_t              *pGfx,
    const vsoUiLayout_t   *pL,
    const vsoClientDiag_t *pDiag
)
{
    char buf[32];

    s_drawDiagRow(
        pGfx, pL, 0, "LINK STATE", s_linkStateShort(pDiag->linkState),
        s_linkStateFg(pDiag->linkState)
    );
    (void)snprintf(
        buf, sizeof(buf), "#%lu", (unsigned long)pDiag->sessionEpoch
    );
    s_drawDiagRow(pGfx, pL, 1, "SESSION EPOCH", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u ms", (unsigned)pDiag->activePeakPeriodMs
    );
    s_drawDiagRow(pGfx, pL, 2, "PEAK PERIOD", buf, VSO_COL_CYAN);

    (void)snprintf(buf, sizeof(buf), "%lu ms", (unsigned long)pDiag->lastRttMs);
    s_drawDiagRow(pGfx, pL, 3, "PING RTT", buf, VSO_COL_GREEN);

    (void)snprintf(
        buf, sizeof(buf), "%lu / %lu", (unsigned long)pDiag->rxFrames,
        (unsigned long)pDiag->txFrames
    );
    s_drawDiagRow(pGfx, pL, 4, "RX / TX FRAMES", buf, VSO_COL_TEXT);

    uint32_t wireErrs = pDiag->rxCrcErrors + pDiag->rxCobsErrors +
                        pDiag->rxLengthErrors + pDiag->rxOverflowErrors +
                        pDiag->rxDecodeErrors;
    (void)snprintf(
        buf, sizeof(buf), "%lu (CRC:%lu)", (unsigned long)wireErrs,
        (unsigned long)pDiag->rxCrcErrors
    );
    s_drawDiagRow(
        pGfx, pL, 5, "WIRE ERRORS", buf,
        (wireErrs == 0U) ? VSO_COL_GREEN : VSO_COL_RED
    );

    (void)snprintf(
        buf, sizeof(buf), "%lu / %lu", (unsigned long)pDiag->acksOk,
        (unsigned long)pDiag->nacks
    );
    s_drawDiagRow(
        pGfx, pL, 6, "ACKS / NACKS", buf,
        (pDiag->nacks == 0U) ? VSO_COL_TEXT : VSO_COL_AMBER
    );

    (void)snprintf(
        buf, sizeof(buf), "%lu   [PAGE 1/2]", (unsigned long)pDiag->reconnects
    );
    s_drawDiagRow(pGfx, pL, 7, "RECONNECTS", buf, VSO_COL_TEXT_DIM);
}

static void
s_drawDiagPageSystem
(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
)
{
    char buf[32];

    (void)snprintf(
        buf, sizeof(buf), "%lu B", (unsigned long)pDiag->rtosFreeHeapBytes
    );
    s_drawDiagRow(pGfx, pL, 0, "RTOS FREE HEAP", buf, VSO_COL_GREEN);

    (void)snprintf(
        buf, sizeof(buf), "%lu B", (unsigned long)pDiag->rtosMinHeapBytes
    );
    s_drawDiagRow(pGfx, pL, 1, "MIN FREE HEAP", buf, VSO_COL_CYAN);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosProtoStackHwm
    );
    s_drawDiagRow(pGfx, pL, 2, "PROTO STACK HWM", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosInputStackHwm
    );
    s_drawDiagRow(pGfx, pL, 3, "INPUT STACK HWM", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosDisplayStackHwm
    );
    s_drawDiagRow(pGfx, pL, 4, "DISP STACK HWM", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u dev / %u sess", (unsigned)pState->deviceCount,
        (unsigned)pState->sessionCount
    );
    s_drawDiagRow(pGfx, pL, 5, "AUDIO ITEMS", buf, VSO_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%lu", (unsigned long)pState->completedSnapshots
    );
    s_drawDiagRow(pGfx, pL, 6, "SNAPSHOTS", buf, VSO_COL_TEXT);

    const char *pBoard =
        ((pDiag->pBoardName != NULL) && (pDiag->pBoardName[0] != '\0'))
            ? pDiag->pBoardName
            : "Embedded";
    (void)snprintf(buf, sizeof(buf), "%s [2/2]", pBoard);
    s_drawDiagRow(pGfx, pL, 7, "BOARD", buf, VSO_COL_TEXT_DIM);
}

static void
s_drawModeDiagnostics
(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag
)
{
    const int32_t cardY = pL->bodyY + 4;
    const int32_t cardH = pL->bodyH - 10;
    vsoGfxFillRoundRect(pGfx, 10, cardY, pL->width - 20, cardH, VSO_COL_CARD);
    vsoGfxDrawRect(pGfx, 10, cardY, pL->width - 20, cardH, VSO_COL_BORDER);

    if (pApp->diagScroll == 0U)
    {
        s_drawDiagPageLink(pGfx, pL, pDiag);
    }
    else
    {
        s_drawDiagPageSystem(pGfx, pL, pState, pDiag);
    }
}

static void
s_renderStripContents
(
    vsoGfx_t               *pGfx,
    const vsoUiLayout_t    *pL,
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

    /* Draw only the bands this strip overlaps; drawing is strip-clipped. */
    const int32_t stripTop    = (int32_t)pGfx->stripY;
    const int32_t stripBottom = stripTop + (int32_t)pGfx->stripH;
    if (stripTop < UI_HEADER_H)
    {
        s_drawHeader(pGfx, pL, pApp, pDiag);
    }
    if (stripBottom > pL->footerY)
    {
        s_drawFooter(pGfx, pL, pApp->mode);
    }
    if ((stripTop >= pL->footerY) || (stripBottom <= pL->bodyY))
    {
        return;
    }

    bool bReady = (pDiag != NULL) && (pDiag->linkState == VSO_LINK_READY);
    if (!bReady && (pApp->mode != VSO_APP_MODE_SETTINGS) &&
        (pApp->mode != VSO_APP_MODE_DIAGNOSTICS))
    {
        s_drawWaitingOverlay(pGfx, pL, pDiag);
        return;
    }

    switch (pApp->mode)
    {
        case VSO_APP_MODE_MIXER_LIST:
            s_drawModeMixerList(pGfx, pL, pApp, pState);
            break;
        case VSO_APP_MODE_FOCUS_VU: s_drawModeFocusVu(pGfx, pL, pState); break;
        case VSO_APP_MODE_FADER_BANK:
            s_drawModeFaderBank(pGfx, pL, pApp, pState);
            break;
        case VSO_APP_MODE_SETTINGS: s_drawModeSettings(pGfx, pL, pApp); break;
        case VSO_APP_MODE_DIAGNOSTICS:
            s_drawModeDiagnostics(pGfx, pL, pApp, pState, pDiag);
            break;
        default: break;
    }
}
