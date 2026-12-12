/**
 * @file client_ui.c
 * @brief Lean C11 UI renderer for all 5 VMX Deck modes, laid out
 *        from a @ref vmxDeckUiDisplaySpec_t.
 *
 * Every coordinate is derived from @ref vmxDeckUiLayout_t, computed once per
 * render by `s_computeLayout()`. Elements keep fixed pixel sizes and are
 * anchored to the panel or body edges, so the 320x240 reference layout comes
 * out pixel-identical (pinned by `ClientUiGoldenTest`) while taller panels
 * gain Mixer List rows and wider ones Fader Bank columns.
 */

/* ==== Application Includes ================================================ */

#include <vmxdeck/client_core/client_ui.h>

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

/** @brief Pixel layout derived from a @ref vmxDeckUiDisplaySpec_t. */
typedef struct vmxDeckUiLayout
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
} vmxDeckUiLayout_t;

/* ==== Forward Declarations ================================================ */

static void
s_computeLayout(const vmxDeckUiDisplaySpec_t *pSpec, vmxDeckUiLayout_t *pL);
static size_t   s_charsFit(int32_t widthPx, int32_t advPx, size_t cap);
static int32_t  s_minI32(int32_t a, int32_t b);
static uint32_t s_stripsOverlapping(
    const vmxDeckUiDisplaySpec_t *pSpec,
    int32_t                       y0,
    int32_t                       y1
);

static void        s_formatPercent(char *pBuf, size_t cap, uint8_t pct);
static const char *s_linkStateShort(vmxDeckClientLinkState_t st);
static uint16_t    s_linkStateBg(vmxDeckClientLinkState_t st);
static uint16_t    s_linkStateFg(vmxDeckClientLinkState_t st);
static void        s_drawHeader(
    vmxDeckGfx_t              *pGfx,
    const vmxDeckUiLayout_t   *pL,
    const vmxDeckClientApp_t  *pApp,
    const vmxDeckClientDiag_t *pDiag
);
static void s_drawFooter(
    vmxDeckGfx_t            *pGfx,
    const vmxDeckUiLayout_t *pL,
    vmxDeckAppMode_t         mode
);
static void s_drawWaitingOverlay(
    vmxDeckGfx_t              *pGfx,
    const vmxDeckUiLayout_t   *pL,
    const vmxDeckClientDiag_t *pDiag
);
static void s_drawEmptyHint(
    vmxDeckGfx_t            *pGfx,
    const vmxDeckUiLayout_t *pL,
    int32_t                  blockW,
    const char              *pText
);
static void s_drawModeMixerList(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState
);
static void s_drawModeFocusVu(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientState_t *pState
);
static void s_drawModeFaderBank(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState
);
static void s_drawModeSettings(
    vmxDeckGfx_t             *pGfx,
    const vmxDeckUiLayout_t  *pL,
    const vmxDeckClientApp_t *pApp
);
static void s_drawDiagRow(
    vmxDeckGfx_t            *pGfx,
    const vmxDeckUiLayout_t *pL,
    int32_t                  row,
    const char              *pKey,
    const char              *pVal,
    uint16_t                 valCol
);
static void s_drawDiagPageLink(
    vmxDeckGfx_t              *pGfx,
    const vmxDeckUiLayout_t   *pL,
    const vmxDeckClientDiag_t *pDiag
);
static void s_drawDiagPageSystem(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag
);
static void s_drawModeDiagnostics(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag
);
static void s_renderStripContents(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag
);

/* ==== Public Function Implementations ===================================== */

uint8_t
vmxDeckUiRender
(
    const vmxDeckUiTarget_t    *pTarget,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag,
    uint32_t                    dirtyStripsMask
)
{
    if ((pTarget == NULL) || (pTarget->pStripBufA == NULL) ||
        (pTarget->pFlushFn == NULL) || (pApp == NULL) || (pState == NULL) ||
        !vmxDeckUiDisplaySpecIsValid(&pTarget->display))
    {
        return 0U;
    }

    vmxDeckClientDiag_t zeroDiag;
    if (pDiag == NULL)
    {
        memset(&zeroDiag, 0, sizeof(zeroDiag));
        pDiag = &zeroDiag;
    }

    const vmxDeckUiDisplaySpec_t *pSpec = &pTarget->display;
    vmxDeckUiLayout_t             layout;
    s_computeLayout(pSpec, &layout);

    const uint8_t stripCount = vmxDeckUiStripCount(pSpec);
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

        vmxDeckGfx_t gfx;
        vmxDeckGfxBeginStrip(&gfx, pBuf, pSpec->width, y0, pSpec->stripHeight);
        s_renderStripContents(&gfx, &layout, pApp, pState, pDiag);

        pTarget->pFlushFn(
            0U, y0, (uint16_t)(pSpec->width - 1U), y1, pBuf, pTarget->pUserData
        );
        rendered++;
    }
    return rendered;
}

uint32_t
vmxDeckUiPeakDirtyMask
(
    vmxDeckAppMode_t              mode,
    const vmxDeckUiDisplaySpec_t *pSpec
)
{
    if (!vmxDeckUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }

    vmxDeckUiLayout_t layout;
    s_computeLayout(pSpec, &layout);

    switch (mode)
    {
        case VMXDECK_APP_MODE_MIXER_LIST:
        {
            /* Every visible row carries a live peak meter. */
            const int32_t top = layout.bodyY + UI_LIST_TOP_PAD;
            return s_stripsOverlapping(
                pSpec, top,
                top + ((int32_t)layout.listRows * UI_LIST_PITCH) -
                    (UI_LIST_PITCH - UI_LIST_CARD_H)
            );
        }
        case VMXDECK_APP_MODE_FOCUS_VU:
        {
            /* The wide peak meter only. */
            const int32_t cardY =
                layout.bodyY + ((layout.bodyH - UI_FOCUS_CARD_H) / 2);
            return s_stripsOverlapping(pSpec, cardY + 130, cardY + 156);
        }
        case VMXDECK_APP_MODE_FADER_BANK:
        {
            /* The vertical fader tracks and meters. */
            const int32_t trackY = layout.bodyY + 4 + 24;
            const int32_t trackH = layout.bodyH - 8 - 60;
            return s_stripsOverlapping(pSpec, trackY, trackY + trackH);
        }
        case VMXDECK_APP_MODE_SETTINGS:
        case VMXDECK_APP_MODE_DIAGNOSTICS:
        default: return 0U;
    }
}

bool
vmxDeckUiDisplaySpecIsValid
(
    const vmxDeckUiDisplaySpec_t *pSpec
)
{
    if ((pSpec == NULL) || (pSpec->stripHeight == 0U) ||
        (pSpec->width < VMXDECK_UI_MIN_WIDTH) ||
        (pSpec->height < VMXDECK_UI_MIN_HEIGHT) ||
        (pSpec->width > VMXDECK_UI_MAX_DIMENSION) ||
        (pSpec->height > VMXDECK_UI_MAX_DIMENSION))
    {
        return false;
    }
    return ((pSpec->height % pSpec->stripHeight) == 0U) &&
           ((pSpec->height / pSpec->stripHeight) <= VMXDECK_UI_MAX_STRIPS);
}

uint8_t
vmxDeckUiStripCount
(
    const vmxDeckUiDisplaySpec_t *pSpec
)
{
    if (!vmxDeckUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }
    return (uint8_t)(pSpec->height / pSpec->stripHeight);
}

uint32_t
vmxDeckUiAllStripsMask
(
    const vmxDeckUiDisplaySpec_t *pSpec
)
{
    const uint8_t count = vmxDeckUiStripCount(pSpec);
    if (count >= VMXDECK_UI_MAX_STRIPS)
    {
        return UINT32_MAX;
    }
    return ((uint32_t)1U << count) - 1U;
}

uint8_t
vmxDeckUiMixerListRows
(
    const vmxDeckUiDisplaySpec_t *pSpec
)
{
    if (!vmxDeckUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }
    vmxDeckUiLayout_t layout;
    s_computeLayout(pSpec, &layout);
    return layout.listRows;
}

uint8_t
vmxDeckUiFaderBankColumns
(
    const vmxDeckUiDisplaySpec_t *pSpec
)
{
    if (!vmxDeckUiDisplaySpecIsValid(pSpec))
    {
        return 0U;
    }
    vmxDeckUiLayout_t layout;
    s_computeLayout(pSpec, &layout);
    return layout.faderCols;
}

/* ==== Static Function Implementations ===================================== */

static void
s_computeLayout
(
    const vmxDeckUiDisplaySpec_t *pSpec,
    vmxDeckUiLayout_t            *pL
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
    /* vmxDeckGfxDrawText() treats 0 as "no limit", so never return it. */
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
    const vmxDeckUiDisplaySpec_t *pSpec,
    int32_t                       y0,
    int32_t                       y1
)
{
    const int32_t stripH = (int32_t)pSpec->stripHeight;
    const uint8_t count  = vmxDeckUiStripCount(pSpec);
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
    vmxDeckClientLinkState_t st
)
{
    switch (st)
    {
        case VMXDECK_LINK_READY: return "SYNCED";
        case VMXDECK_LINK_SYNCING: return "SYNC..";
        case VMXDECK_LINK_HANDSHAKING: return "HELLO";
        case VMXDECK_LINK_DISCONNECTED:
        default: return "OFFLINE";
    }
}

static uint16_t
s_linkStateBg
(
    vmxDeckClientLinkState_t st
)
{
    switch (st)
    {
        case VMXDECK_LINK_READY: return VMXDECK_COL_GREEN_DARK;
        case VMXDECK_LINK_SYNCING:
        case VMXDECK_LINK_HANDSHAKING: return VMXDECK_RGB565(120U, 68U, 8U);
        default: return VMXDECK_COL_RED_DARK;
    }
}

static uint16_t
s_linkStateFg
(
    vmxDeckClientLinkState_t st
)
{
    switch (st)
    {
        case VMXDECK_LINK_READY: return VMXDECK_COL_GREEN;
        case VMXDECK_LINK_SYNCING:
        case VMXDECK_LINK_HANDSHAKING: return VMXDECK_COL_AMBER;
        default: return VMXDECK_COL_RED;
    }
}

static void
s_drawHeader
(
    vmxDeckGfx_t              *pGfx,
    const vmxDeckUiLayout_t   *pL,
    const vmxDeckClientApp_t  *pApp,
    const vmxDeckClientDiag_t *pDiag
)
{
    vmxDeckGfxFillRect(
        pGfx, 0, 0, pL->width, UI_HEADER_H - 1, VMXDECK_COL_HEADER
    );
    vmxDeckGfxFillRect(
        pGfx, 0, UI_HEADER_H - 1, pL->width, 1, VMXDECK_COL_BORDER
    );

    vmxDeckGfxDrawText(pGfx, 8, 5, "VMX", 3U, VMXDECK_COL_CYAN, 2U);

    /* Mode pill. */
    vmxDeckGfxFillRoundRect(pGfx, 54, 4, 86, 16, VMXDECK_COL_CARD);
    vmxDeckGfxDrawRect(pGfx, 54, 4, 86, 16, VMXDECK_COL_CYAN);
    vmxDeckGfxDrawText(
        pGfx, 60, 8, vmxDeckAppModeName(pApp->mode), 12U, VMXDECK_COL_TEXT, 1U
    );

    /* Mode index badge (e.g., 1/5). */
    char idxBuf[8];
    (void)snprintf(
        idxBuf, sizeof(idxBuf), "%u/%u", (unsigned)pApp->mode + 1U,
        (unsigned)VMXDECK_APP_MODE_COUNT
    );
    vmxDeckGfxDrawText(pGfx, 148, 8, idxBuf, 4U, VMXDECK_COL_TEXT_DIM, 1U);

    /* Right-aligned link status pill. */
    vmxDeckClientLinkState_t ls =
        (pDiag != NULL) ? pDiag->linkState : VMXDECK_LINK_DISCONNECTED;
    vmxDeckGfxFillRoundRect(pGfx, pL->width - 66, 4, 58, 16, s_linkStateBg(ls));
    vmxDeckGfxDrawText(
        pGfx, pL->width - 58, 8, s_linkStateShort(ls), 7U, s_linkStateFg(ls), 1U
    );
}

static void
s_drawFooter
(
    vmxDeckGfx_t            *pGfx,
    const vmxDeckUiLayout_t *pL,
    vmxDeckAppMode_t         mode
)
{
    vmxDeckGfxFillRect(pGfx, 0, pL->footerY, pL->width, 1, VMXDECK_COL_BORDER);
    vmxDeckGfxFillRect(
        pGfx, 0, pL->footerY + 1, pL->width, UI_FOOTER_H - 1, VMXDECK_COL_HEADER
    );

    const char *pHint = "K1:SEL/MODE   K2:VOL/MUTE   HOLD K1:SLEEP";
    if (mode == VMXDECK_APP_MODE_SETTINGS)
    {
        pHint = "K1:ROW/MODE   K2:ADJUST/APPLY";
    }
    else if (mode == VMXDECK_APP_MODE_DIAGNOSTICS)
    {
        pHint = "K1:PAGE/MODE  K2:PING";
    }
    vmxDeckGfxDrawText(
        pGfx, 8, pL->footerY + 8, pHint,
        s_charsFit(pL->width - 16, UI_GLYPH_ADV, 50U), VMXDECK_COL_TEXT_DIM, 1U
    );
}

static void
s_drawWaitingOverlay
(
    vmxDeckGfx_t              *pGfx,
    const vmxDeckUiLayout_t   *pL,
    const vmxDeckClientDiag_t *pDiag
)
{
    /* Fixed-size card centred in the body, narrowed on small panels. */
    const int32_t ow = s_minI32(UI_OVERLAY_W, pL->width - 16);
    const int32_t ox = (pL->width - ow) / 2;
    const int32_t oy = pL->bodyY + ((pL->bodyH - UI_OVERLAY_H) / 2);
    const int32_t tx = ox + s_minI32(18, (ow - UI_OVERLAY_TEXT_W) / 2);

    vmxDeckGfxFillRoundRect(pGfx, ox, oy, ow, UI_OVERLAY_H, VMXDECK_COL_CARD);
    vmxDeckGfxDrawRect(pGfx, ox, oy, ow, UI_OVERLAY_H, VMXDECK_COL_BORDER);

    vmxDeckGfxDrawText(
        pGfx, tx, oy + 18, "WAITING FOR HOST", 20U, VMXDECK_COL_CYAN, 2U
    );

    vmxDeckClientLinkState_t ls =
        (pDiag != NULL) ? pDiag->linkState : VMXDECK_LINK_DISCONNECTED;
    char statusLine[40];
    (void)snprintf(
        statusLine, sizeof(statusLine), "Link: %s  (USB-C / UART)",
        s_linkStateShort(ls)
    );
    vmxDeckGfxDrawText(
        pGfx, tx, oy + 52, statusLine, 38U, VMXDECK_COL_TEXT, 1U
    );
    vmxDeckGfxDrawText(
        pGfx, tx, oy + 70, "Sending CLIENT_HELLO every 1.0s...", 38U,
        VMXDECK_COL_TEXT_DIM, 1U
    );
    vmxDeckGfxDrawText(
        pGfx, tx, oy + 90, "Push K1 for Settings or Diagnostics", 38U,
        VMXDECK_COL_AMBER, 1U
    );
}

static void
s_drawEmptyHint
(
    vmxDeckGfx_t            *pGfx,
    const vmxDeckUiLayout_t *pL,
    int32_t                  blockW,
    const char              *pText
)
{
    /* Centres a blockW-wide text block slightly above the body's middle. */
    vmxDeckGfxDrawText(
        pGfx, (pL->width - blockW) / 2, pL->bodyY + (pL->bodyH / 2) - 10, pText,
        32U, VMXDECK_COL_TEXT_DIM, 1U
    );
}

static void
s_drawModeMixerList
(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState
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

        const vmxDeckClientItemRef_t *pRef = &pState->items[idx];
        bool                          bSelected =
            pState->bHasSelection && (idx == pState->selectedIndex);

        const char    *pName;
        vmxDeckUq115_t volume;
        vmxDeckUq115_t peak;
        vmxDeckUq115_t peakH;
        bool           bMuted;
        bool           bReadonly = false;
        bool           bIsDef    = false;

        if (pRef->bIsDevice)
        {
            const vmxDeckClientDevice_t *pDev = &pState->devices[pRef->slot];
            pName                             = pDev->name;
            volume                            = pDev->volume;
            peak                              = pDev->peak;
            peakH                             = pDev->peakHold;
            bMuted                            = (pDev->bIsMuted != 0U);
            bIsDef                            = (pDev->bIsDefault != 0U);
        }
        else
        {
            const vmxDeckClientSession_t *pSess = &pState->sessions[pRef->slot];
            pName                               = pSess->name;
            volume                              = pSess->volume;
            peak                                = pSess->peak;
            peakH                               = pSess->peakHold;
            bMuted                              = (pSess->bIsMuted != 0U);
            bReadonly =
                (pSess->controlCapability ==
                 (uint8_t)VMXDECK_CONTROL_UNSUPPORTED);
        }

        int32_t ry = listTop + ((int32_t)row * UI_LIST_PITCH);
        vmxDeckGfxFillRoundRect(
            pGfx, 6, ry, cardW, UI_LIST_CARD_H,
            bSelected ? VMXDECK_COL_CARD_SEL : VMXDECK_COL_CARD
        );
        vmxDeckGfxDrawRect(
            pGfx, 6, ry, cardW, UI_LIST_CARD_H,
            bSelected ? VMXDECK_COL_CYAN : VMXDECK_COL_BORDER
        );

        /* Left tag pill: [D*] / [D] / [S]. */
        const char *pTag = "S ";
        if (pRef->bIsDevice)
        {
            pTag = bIsDef ? "D*" : "D ";
        }
        uint16_t tagCol =
            pRef->bIsDevice ? VMXDECK_COL_CYAN : VMXDECK_COL_INDIGO;
        vmxDeckGfxDrawText(pGfx, 12, ry + 5, pTag, 2U, tagCol, 1U);

        /* Name. */
        vmxDeckGfxDrawText(
            pGfx, 30, ry + 5, pName, nameChars,
            bSelected ? VMXDECK_COL_WHITE : VMXDECK_COL_TEXT, 1U
        );

        /* Right-aligned percentage or MUTE / RO indicator. */
        if (bReadonly)
        {
            vmxDeckGfxDrawText(
                pGfx, valueX, ry + 5, "READ", 4U, VMXDECK_COL_TEXT_DIM, 1U
            );
        }
        else if (bMuted)
        {
            vmxDeckGfxDrawText(
                pGfx, valueX, ry + 5, "MUTE", 4U, VMXDECK_COL_RED, 1U
            );
        }
        else
        {
            char pct[8];
            s_formatPercent(pct, sizeof(pct), vmxDeckUq115ToPercent(volume));
            vmxDeckGfxDrawText(
                pGfx, valueX, ry + 5, pct, 4U, VMXDECK_COL_TEXT, 1U
            );
        }

        /* Volume bar across the card. */
        int32_t barX = 12;
        int32_t barW = pL->width - 32;
        int32_t volW =
            (int32_t)(((uint32_t)vmxDeckUq115Clamp(volume) * (uint32_t)barW) /
                      VMXDECK_UQ1_15_ONE);
        uint16_t barCol =
            pRef->bIsDevice ? VMXDECK_COL_CYAN : VMXDECK_COL_INDIGO;
        if (bMuted)
        {
            barCol = VMXDECK_COL_RED;
        }
        vmxDeckGfxFillRect(pGfx, barX, ry + 16, barW, 7, VMXDECK_COL_TRACK);
        if (volW > 0)
        {
            vmxDeckGfxFillRect(pGfx, barX, ry + 16, volW, 7, barCol);
        }

        /* Live peak meter directly beneath volume bar. */
        vmxDeckGfxDrawVuBarH(
            pGfx, barX, ry + 25, barW, 5, peak, peakH, VMXDECK_COL_TRACK
        );
    }

    /* Scrollbar when itemCount > visible. */
    if (pState->itemCount > visible)
    {
        int32_t trackX = pL->width - 8;
        int32_t trackY = listTop;
        int32_t trackH = ((int32_t)visible * UI_LIST_PITCH) -
                         (UI_LIST_PITCH - UI_LIST_CARD_H);
        vmxDeckGfxFillRect(pGfx, trackX, trackY, 4, trackH, VMXDECK_COL_TRACK);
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
        vmxDeckGfxFillRect(pGfx, trackX, thumbY, 4, thumbH, VMXDECK_COL_CYAN);
    }
}

static void
s_drawModeFocusVu
(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientState_t *pState
)
{
    vmxDeckClientItemRef_t ref;
    if (!vmxDeckClientStateGetSelected(pState, &ref))
    {
        s_drawEmptyHint(pGfx, pL, 160, "No item selected");
        return;
    }

    const char    *pName;
    const char    *pSubtitle;
    vmxDeckUq115_t volume;
    vmxDeckUq115_t peak;
    vmxDeckUq115_t peakH;
    bool           bMuted;
    bool           bReadonly = false;
    uint16_t       accent    = VMXDECK_COL_CYAN;

    if (ref.bIsDevice)
    {
        const vmxDeckClientDevice_t *pDev = &pState->devices[ref.slot];
        pName                             = pDev->name;
        pSubtitle = (pDev->bIsDefault != 0U) ? "DEFAULT OUTPUT DEVICE"
                                             : "AUDIO OUTPUT DEVICE";
        volume    = pDev->volume;
        peak      = pDev->peak;
        peakH     = pDev->peakHold;
        bMuted    = (pDev->bIsMuted != 0U);
    }
    else
    {
        const vmxDeckClientSession_t *pSess = &pState->sessions[ref.slot];
        pName                               = pSess->name;
        bReadonly =
            (pSess->controlCapability == (uint8_t)VMXDECK_CONTROL_UNSUPPORTED);
        pSubtitle = bReadonly ? "AUDIO SESSION (READ-ONLY)" : "AUDIO SESSION";
        volume    = pSess->volume;
        peak      = pSess->peak;
        peakH     = pSess->peakHold;
        bMuted    = (pSess->bIsMuted != 0U);
        accent    = VMXDECK_COL_INDIGO;
    }

    /* Fixed-height card centred in the body, full width. */
    const int32_t w  = pL->width;
    const int32_t cy = pL->bodyY + ((pL->bodyH - UI_FOCUS_CARD_H) / 2);

    vmxDeckGfxFillRoundRect(
        pGfx, 10, cy, w - 20, UI_FOCUS_CARD_H, VMXDECK_COL_CARD
    );
    vmxDeckGfxDrawRect(
        pGfx, 10, cy, w - 20, UI_FOCUS_CARD_H, bMuted ? VMXDECK_COL_RED : accent
    );

    vmxDeckGfxDrawText(
        pGfx, 20, cy + 8, pSubtitle, s_charsFit(w - 116, UI_GLYPH_ADV, 255U),
        accent, 1U
    );
    vmxDeckGfxDrawText(
        pGfx, 20, cy + 22, pName, s_charsFit(w - 56, 2 * UI_GLYPH_ADV, 255U),
        VMXDECK_COL_WHITE, 2U
    );

    /* Giant volume readout. */
    char pct[8];
    s_formatPercent(pct, sizeof(pct), vmxDeckUq115ToPercent(volume));
    vmxDeckGfxDrawText(
        pGfx, 20, cy + 48, pct, 4U,
        bMuted ? VMXDECK_COL_TEXT_DIM : VMXDECK_COL_WHITE, 3U
    );

    if (bMuted)
    {
        vmxDeckGfxFillRoundRect(
            pGfx, w - 122, cy + 48, 100, 24, VMXDECK_COL_RED_DARK
        );
        vmxDeckGfxDrawRect(pGfx, w - 122, cy + 48, 100, 24, VMXDECK_COL_RED);
        vmxDeckGfxDrawText(
            pGfx, w - 102, cy + 53, "MUTED", 5U, VMXDECK_COL_RED, 2U
        );
    }
    else if (bReadonly)
    {
        vmxDeckGfxFillRoundRect(
            pGfx, w - 128, cy + 48, 106, 24, VMXDECK_COL_TRACK
        );
        vmxDeckGfxDrawRect(pGfx, w - 128, cy + 48, 106, 24, VMXDECK_COL_BORDER);
        vmxDeckGfxDrawText(
            pGfx, w - 116, cy + 56, "READ-ONLY", 9U, VMXDECK_COL_TEXT_DIM, 1U
        );
    }

    /* Thick volume bar. */
    vmxDeckGfxDrawText(
        pGfx, 20, cy + 82, "VOLUME", 6U, VMXDECK_COL_TEXT_DIM, 1U
    );
    int32_t barW = w - 40;
    int32_t volW =
        (int32_t)(((uint32_t)vmxDeckUq115Clamp(volume) * (uint32_t)barW) /
                  VMXDECK_UQ1_15_ONE);
    vmxDeckGfxFillRect(pGfx, 20, cy + 93, barW, 18, VMXDECK_COL_TRACK);
    if (volW > 0)
    {
        vmxDeckGfxFillRect(
            pGfx, 20, cy + 93, volW, 18, bMuted ? VMXDECK_COL_RED : accent
        );
    }
    vmxDeckGfxDrawRect(pGfx, 20, cy + 93, barW, 18, VMXDECK_COL_BORDER);

    /* Wide high-resolution live VU meter. */
    vmxDeckGfxDrawText(
        pGfx, 20, cy + 119, "PEAK METER", 10U, VMXDECK_COL_TEXT_DIM, 1U
    );
    vmxDeckGfxDrawVuBarH(
        pGfx, 20, cy + 130, barW, 26, peak, peakH, VMXDECK_COL_TRACK
    );
    vmxDeckGfxDrawRect(pGfx, 20, cy + 130, barW, 26, VMXDECK_COL_BORDER);

    /* Scale markings, placed at fixed fractions of the meter (x/280). */
    const int32_t scaleY = cy + 162;
    vmxDeckGfxDrawText(pGfx, 20, scaleY, "-inf", 4U, VMXDECK_COL_TEXT_DIM, 1U);
    vmxDeckGfxDrawText(
        pGfx, 20 + ((barW * 90) / 280), scaleY, "-12dB", 5U,
        VMXDECK_COL_TEXT_DIM, 1U
    );
    vmxDeckGfxDrawText(
        pGfx, 20 + ((barW * 184) / 280), scaleY, "-6dB", 4U, VMXDECK_COL_AMBER,
        1U
    );
    vmxDeckGfxDrawText(
        pGfx, 20 + barW - 24, scaleY, "0dB", 3U, VMXDECK_COL_RED, 1U
    );
}

static void
s_drawModeFaderBank
(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState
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

        const vmxDeckClientItemRef_t *pRef = &pState->items[idx];
        bool                          bSelected =
            pState->bHasSelection && (idx == pState->selectedIndex);

        const char    *pName;
        vmxDeckUq115_t volume;
        vmxDeckUq115_t peak;
        vmxDeckUq115_t peakH;
        bool           bMuted;

        if (pRef->bIsDevice)
        {
            const vmxDeckClientDevice_t *pDev = &pState->devices[pRef->slot];
            pName                             = pDev->name;
            volume                            = pDev->volume;
            peak                              = pDev->peak;
            peakH                             = pDev->peakHold;
            bMuted                            = (pDev->bIsMuted != 0U);
        }
        else
        {
            const vmxDeckClientSession_t *pSess = &pState->sessions[pRef->slot];
            pName                               = pSess->name;
            volume                              = pSess->volume;
            peak                                = pSess->peak;
            peakH                               = pSess->peakHold;
            bMuted                              = (pSess->bIsMuted != 0U);
        }

        int32_t cx = UI_FADER_X0 + ((int32_t)c * UI_FADER_PITCH);
        vmxDeckGfxFillRoundRect(
            pGfx, cx, cardY, UI_FADER_CARD_W, cardH,
            bSelected ? VMXDECK_COL_CARD_SEL : VMXDECK_COL_CARD
        );
        vmxDeckGfxDrawRect(
            pGfx, cx, cardY, UI_FADER_CARD_W, cardH,
            bSelected ? VMXDECK_COL_CYAN : VMXDECK_COL_BORDER
        );

        /* Top value / mute lamp. */
        if (bMuted)
        {
            vmxDeckGfxFillRect(
                pGfx, cx + 10, cardY + 5, 52, 13, VMXDECK_COL_RED_DARK
            );
            vmxDeckGfxDrawText(
                pGfx, cx + 22, cardY + 8, "MUTE", 4U, VMXDECK_COL_RED, 1U
            );
        }
        else
        {
            char pct[8];
            s_formatPercent(pct, sizeof(pct), vmxDeckUq115ToPercent(volume));
            vmxDeckGfxDrawText(
                pGfx, cx + 22, cardY + 8, pct, 4U, VMXDECK_COL_TEXT, 1U
            );
        }

        /* Vertical volume fader track (left) + VU meter (right). */
        int32_t trkY = cardY + 24;
        int32_t trkH = cardH - 60;
        int32_t fillH =
            (int32_t)(((uint32_t)vmxDeckUq115Clamp(volume) * (uint32_t)trkH) /
                      VMXDECK_UQ1_15_ONE);
        uint16_t fillCol =
            pRef->bIsDevice ? VMXDECK_COL_CYAN : VMXDECK_COL_INDIGO;
        if (bMuted)
        {
            fillCol = VMXDECK_COL_RED;
        }

        vmxDeckGfxFillRect(pGfx, cx + 14, trkY, 20, trkH, VMXDECK_COL_TRACK);
        if (fillH > 0)
        {
            vmxDeckGfxFillRect(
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
        vmxDeckGfxFillRect(pGfx, cx + 11, thumbY, 26, 6, VMXDECK_COL_WHITE);

        /* Vertical peak meter. */
        vmxDeckGfxDrawVuBarV(
            pGfx, cx + 44, trkY, 14, trkH, peak, peakH, VMXDECK_COL_TRACK
        );

        /* Channel tag & short label at bottom. */
        const int32_t cardBottom = cardY + cardH;
        vmxDeckGfxDrawText(
            pGfx, cx + 6, cardBottom - 28, pRef->bIsDevice ? "DEV" : "APP", 3U,
            pRef->bIsDevice ? VMXDECK_COL_CYAN : VMXDECK_COL_INDIGO, 1U
        );
        vmxDeckGfxDrawText(
            pGfx, cx + 6, cardBottom - 16, pName, 10U, VMXDECK_COL_TEXT, 1U
        );
    }
}

static void
s_drawModeSettings
(
    vmxDeckGfx_t             *pGfx,
    const vmxDeckUiLayout_t  *pL,
    const vmxDeckClientApp_t *pApp
)
{
    static const char *const settingLabels[VMXDECK_SETTING_COUNT] = {
        "Peak Meter Rate",
        "Volume Step Size",
        "LCD Backlight PWM",
        "Resync Host State",
    };

    /* Values are right-anchored; labels shrink to stay clear of them. */
    const int32_t w                             = pL->width;
    const int32_t valueX[VMXDECK_SETTING_COUNT] = {
        w - 106, /* VMXDECK_SETTING_PEAK_RATE */
        w - 94,  /* VMXDECK_SETTING_VOL_STEP */
        w - 154, /* VMXDECK_SETTING_BACKLIGHT (bar start) */
        w - 124, /* VMXDECK_SETTING_RESYNC */
    };

    char valBuf[24];
    for (uint8_t i = 0U; i < (uint8_t)VMXDECK_SETTING_COUNT; ++i)
    {
        bool    bSelected = (pApp->settingsCursor == i);
        int32_t ry        = pL->bodyY + 8 + ((int32_t)i * 44);
        int32_t vx        = valueX[i];

        vmxDeckGfxFillRoundRect(
            pGfx, 12, ry, w - 24, 38,
            bSelected ? VMXDECK_COL_CARD_SEL : VMXDECK_COL_CARD
        );
        vmxDeckGfxDrawRect(
            pGfx, 12, ry, w - 24, 38,
            bSelected ? VMXDECK_COL_CYAN : VMXDECK_COL_BORDER
        );

        vmxDeckGfxDrawText(
            pGfx, 22, ry + 15, settingLabels[i],
            s_charsFit(vx - 26, UI_GLYPH_ADV, 22U),
            bSelected ? VMXDECK_COL_WHITE : VMXDECK_COL_TEXT, 1U
        );

        switch ((vmxDeckSettingItem_t)i)
        {
            case VMXDECK_SETTING_PEAK_RATE:
            {
                uint16_t p = vmxDeckClientAppPeakPeriodMs(pApp);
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
                vmxDeckGfxDrawText(
                    pGfx, vx, ry + 15, valBuf, 14U, VMXDECK_COL_CYAN, 1U
                );
                break;
            }
            case VMXDECK_SETTING_VOL_STEP:
                (void)snprintf(
                    valBuf, sizeof(valBuf), "<  %u%%  >",
                    (unsigned)vmxDeckClientAppVolStepPct(pApp)
                );
                vmxDeckGfxDrawText(
                    pGfx, vx, ry + 15, valBuf, 12U, VMXDECK_COL_CYAN, 1U
                );
                break;

            case VMXDECK_SETTING_BACKLIGHT:
            {
                uint8_t bl = pApp->settings.backlightPct;
                int32_t bw = (int32_t)(((uint32_t)bl * 64U) / 100U);
                vmxDeckGfxFillRect(
                    pGfx, vx, ry + 14, 64, 10, VMXDECK_COL_TRACK
                );
                vmxDeckGfxFillRect(
                    pGfx, vx, ry + 14, bw, 10, VMXDECK_COL_AMBER
                );
                (void)snprintf(valBuf, sizeof(valBuf), "%3u%%", (unsigned)bl);
                vmxDeckGfxDrawText(
                    pGfx, vx + 74, ry + 15, valBuf, 6U, VMXDECK_COL_AMBER, 1U
                );
                break;
            }

            case VMXDECK_SETTING_RESYNC:
                vmxDeckGfxDrawText(
                    pGfx, vx, ry + 15, "[PUSH K2 SYNC]", 16U, VMXDECK_COL_GREEN,
                    1U
                );
                break;

            default: break;
        }
    }
}

static void
s_drawDiagRow
(
    vmxDeckGfx_t            *pGfx,
    const vmxDeckUiLayout_t *pL,
    int32_t                  row,
    const char              *pKey,
    const char              *pVal,
    uint16_t                 valCol
)
{
    int32_t y = pL->bodyY + 12 + (row * 21);
    vmxDeckGfxDrawText(pGfx, 20, y, pKey, 20U, VMXDECK_COL_TEXT_DIM, 1U);
    vmxDeckGfxDrawText(
        pGfx, 152, y, pVal, s_charsFit(pL->width - 176, UI_GLYPH_ADV, 24U),
        valCol, 1U
    );
}

static void
s_drawDiagPageLink
(
    vmxDeckGfx_t              *pGfx,
    const vmxDeckUiLayout_t   *pL,
    const vmxDeckClientDiag_t *pDiag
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
    s_drawDiagRow(pGfx, pL, 1, "SESSION EPOCH", buf, VMXDECK_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u ms", (unsigned)pDiag->activePeakPeriodMs
    );
    s_drawDiagRow(pGfx, pL, 2, "PEAK PERIOD", buf, VMXDECK_COL_CYAN);

    (void)snprintf(buf, sizeof(buf), "%lu ms", (unsigned long)pDiag->lastRttMs);
    s_drawDiagRow(pGfx, pL, 3, "PING RTT", buf, VMXDECK_COL_GREEN);

    (void)snprintf(
        buf, sizeof(buf), "%lu / %lu", (unsigned long)pDiag->rxFrames,
        (unsigned long)pDiag->txFrames
    );
    s_drawDiagRow(pGfx, pL, 4, "RX / TX FRAMES", buf, VMXDECK_COL_TEXT);

    uint32_t wireErrs = pDiag->rxCrcErrors + pDiag->rxCobsErrors +
                        pDiag->rxLengthErrors + pDiag->rxOverflowErrors +
                        pDiag->rxDecodeErrors;
    (void)snprintf(
        buf, sizeof(buf), "%lu (CRC:%lu)", (unsigned long)wireErrs,
        (unsigned long)pDiag->rxCrcErrors
    );
    s_drawDiagRow(
        pGfx, pL, 5, "WIRE ERRORS", buf,
        (wireErrs == 0U) ? VMXDECK_COL_GREEN : VMXDECK_COL_RED
    );

    (void)snprintf(
        buf, sizeof(buf), "%lu / %lu", (unsigned long)pDiag->acksOk,
        (unsigned long)pDiag->nacks
    );
    s_drawDiagRow(
        pGfx, pL, 6, "ACKS / NACKS", buf,
        (pDiag->nacks == 0U) ? VMXDECK_COL_TEXT : VMXDECK_COL_AMBER
    );

    (void)snprintf(
        buf, sizeof(buf), "%lu   [PAGE 1/2]", (unsigned long)pDiag->reconnects
    );
    s_drawDiagRow(pGfx, pL, 7, "RECONNECTS", buf, VMXDECK_COL_TEXT_DIM);
}

static void
s_drawDiagPageSystem
(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag
)
{
    char buf[32];

    (void)snprintf(
        buf, sizeof(buf), "%lu B", (unsigned long)pDiag->rtosFreeHeapBytes
    );
    s_drawDiagRow(pGfx, pL, 0, "RTOS FREE HEAP", buf, VMXDECK_COL_GREEN);

    (void)snprintf(
        buf, sizeof(buf), "%lu B", (unsigned long)pDiag->rtosMinHeapBytes
    );
    s_drawDiagRow(pGfx, pL, 1, "MIN FREE HEAP", buf, VMXDECK_COL_CYAN);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosProtoStackHwm
    );
    s_drawDiagRow(pGfx, pL, 2, "PROTO STACK HWM", buf, VMXDECK_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosInputStackHwm
    );
    s_drawDiagRow(pGfx, pL, 3, "INPUT STACK HWM", buf, VMXDECK_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u words", (unsigned)pDiag->rtosDisplayStackHwm
    );
    s_drawDiagRow(pGfx, pL, 4, "DISP STACK HWM", buf, VMXDECK_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%u dev / %u sess", (unsigned)pState->deviceCount,
        (unsigned)pState->sessionCount
    );
    s_drawDiagRow(pGfx, pL, 5, "AUDIO ITEMS", buf, VMXDECK_COL_TEXT);

    (void)snprintf(
        buf, sizeof(buf), "%lu", (unsigned long)pState->completedSnapshots
    );
    s_drawDiagRow(pGfx, pL, 6, "SNAPSHOTS", buf, VMXDECK_COL_TEXT);

    const char *pBoard =
        ((pDiag->pBoardName != NULL) && (pDiag->pBoardName[0] != '\0'))
            ? pDiag->pBoardName
            : "Embedded";
    (void)snprintf(buf, sizeof(buf), "%s [2/2]", pBoard);
    s_drawDiagRow(pGfx, pL, 7, "BOARD", buf, VMXDECK_COL_TEXT_DIM);
}

static void
s_drawModeDiagnostics
(
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag
)
{
    const int32_t cardY = pL->bodyY + 4;
    const int32_t cardH = pL->bodyH - 10;
    vmxDeckGfxFillRoundRect(
        pGfx, 10, cardY, pL->width - 20, cardH, VMXDECK_COL_CARD
    );
    vmxDeckGfxDrawRect(
        pGfx, 10, cardY, pL->width - 20, cardH, VMXDECK_COL_BORDER
    );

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
    vmxDeckGfx_t               *pGfx,
    const vmxDeckUiLayout_t    *pL,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag
)
{
    if (pApp->bDisplaySleeping)
    {
        vmxDeckGfxClear(pGfx, VMXDECK_COL_BLACK);
        return;
    }

    vmxDeckGfxClear(pGfx, VMXDECK_COL_BG);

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

    bool bReady = (pDiag != NULL) && (pDiag->linkState == VMXDECK_LINK_READY);
    if (!bReady && (pApp->mode != VMXDECK_APP_MODE_SETTINGS) &&
        (pApp->mode != VMXDECK_APP_MODE_DIAGNOSTICS))
    {
        s_drawWaitingOverlay(pGfx, pL, pDiag);
        return;
    }

    switch (pApp->mode)
    {
        case VMXDECK_APP_MODE_MIXER_LIST:
            s_drawModeMixerList(pGfx, pL, pApp, pState);
            break;
        case VMXDECK_APP_MODE_FOCUS_VU:
            s_drawModeFocusVu(pGfx, pL, pState);
            break;
        case VMXDECK_APP_MODE_FADER_BANK:
            s_drawModeFaderBank(pGfx, pL, pApp, pState);
            break;
        case VMXDECK_APP_MODE_SETTINGS:
            s_drawModeSettings(pGfx, pL, pApp);
            break;
        case VMXDECK_APP_MODE_DIAGNOSTICS:
            s_drawModeDiagnostics(pGfx, pL, pApp, pState, pDiag);
            break;
        default: break;
    }
}
