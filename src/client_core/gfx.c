/**
 * @file gfx.c
 * @brief Strip-clipped RGB565 2D graphics primitives and VU meter widgets.
 */

/* ==== Application Includes ================================================ */

#include <vmxdeck/client_core/gfx.h>

/* ==== Public Function Implementations ===================================== */

void
vmxDeckGfxBeginStrip
(
    vmxDeckGfx_t *pGfx,
    uint16_t     *pBuf,
    uint16_t      width,
    uint16_t      stripY,
    uint16_t      stripH
)
{
    pGfx->pBuf   = pBuf;
    pGfx->width  = width;
    pGfx->stripY = stripY;
    pGfx->stripH = stripH;
}

void
vmxDeckGfxClear
(
    vmxDeckGfx_t *pGfx,
    uint16_t      color
)
{
    if ((pGfx == NULL) || (pGfx->pBuf == NULL))
    {
        return;
    }
    size_t count = (size_t)pGfx->width * (size_t)pGfx->stripH;
    for (size_t i = 0U; i < count; ++i)
    {
        pGfx->pBuf[i] = color;
    }
}

void
vmxDeckGfxFillRect
(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    int32_t       w,
    int32_t       h,
    uint16_t      color
)
{
    if ((pGfx == NULL) || (pGfx->pBuf == NULL) || (w <= 0) || (h <= 0))
    {
        return;
    }

    int32_t x0 = x;
    int32_t x1 = x + w;
    int32_t y0 = y;
    int32_t y1 = y + h;

    int32_t sy0 = (int32_t)pGfx->stripY;
    int32_t sy1 = sy0 + (int32_t)pGfx->stripH;

    if (x0 < 0)
    {
        x0 = 0;
    }
    if (x1 > (int32_t)pGfx->width)
    {
        x1 = (int32_t)pGfx->width;
    }
    if (y0 < sy0)
    {
        y0 = sy0;
    }
    if (y1 > sy1)
    {
        y1 = sy1;
    }

    if ((x0 >= x1) || (y0 >= y1))
    {
        return;
    }

    for (int32_t py = y0; py < y1; ++py)
    {
        uint16_t *pRow =
            pGfx->pBuf + ((size_t)(py - sy0) * (size_t)pGfx->width);
        for (int32_t px = x0; px < x1; ++px)
        {
            pRow[px] = color;
        }
    }
}

void
vmxDeckGfxDrawRect
(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    int32_t       w,
    int32_t       h,
    uint16_t      color
)
{
    if ((w <= 0) || (h <= 0))
    {
        return;
    }
    vmxDeckGfxFillRect(pGfx, x, y, w, 1, color);
    vmxDeckGfxFillRect(pGfx, x, y + h - 1, w, 1, color);
    if (h > 2)
    {
        vmxDeckGfxFillRect(pGfx, x, y + 1, 1, h - 2, color);
        vmxDeckGfxFillRect(pGfx, x + w - 1, y + 1, 1, h - 2, color);
    }
}

void
vmxDeckGfxFillRoundRect
(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    int32_t       w,
    int32_t       h,
    uint16_t      color
)
{
    if ((w <= 4) || (h <= 4))
    {
        vmxDeckGfxFillRect(pGfx, x, y, w, h, color);
        return;
    }
    vmxDeckGfxFillRect(pGfx, x + 2, y, w - 4, 1, color);
    vmxDeckGfxFillRect(pGfx, x + 1, y + 1, w - 2, 1, color);
    vmxDeckGfxFillRect(pGfx, x, y + 2, w, h - 4, color);
    vmxDeckGfxFillRect(pGfx, x + 1, y + h - 2, w - 2, 1, color);
    vmxDeckGfxFillRect(pGfx, x + 2, y + h - 1, w - 4, 1, color);
}

void
vmxDeckGfxDrawChar
(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    char          ch,
    uint16_t      color,
    uint8_t       scale
)
{
    if ((pGfx == NULL) || (pGfx->pBuf == NULL) || (scale == 0U))
    {
        return;
    }

    int32_t charH = 7 * (int32_t)scale;
    int32_t sy0   = (int32_t)pGfx->stripY;
    int32_t sy1   = sy0 + (int32_t)pGfx->stripH;
    if (((y + charH) <= sy0) || (y >= sy1))
    {
        return;
    }

    const uint8_t *pCols = vmxDeckFont5x7Glyph(ch);
    for (int32_t c = 0; c < 5; ++c)
    {
        uint8_t bits = pCols[c];
        if (bits == 0U)
        {
            continue;
        }
        int32_t px = x + (c * (int32_t)scale);
        for (int32_t r = 0; r < 7; ++r)
        {
            if ((bits & (1U << (uint32_t)r)) != 0U)
            {
                vmxDeckGfxFillRect(
                    pGfx, px, y + (r * (int32_t)scale), (int32_t)scale,
                    (int32_t)scale, color
                );
            }
        }
    }
}

int32_t
vmxDeckGfxDrawText
(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    const char   *pText,
    size_t        maxChars,
    uint16_t      color,
    uint8_t       scale
)
{
    if ((pGfx == NULL) || (pText == NULL) || (scale == 0U))
    {
        return 0;
    }

    int32_t adv = 6 * (int32_t)scale;
    int32_t cx  = x;
    size_t  i   = 0U;
    while ((pText[i] != '\0') && ((maxChars == 0U) || (i < maxChars)))
    {
        vmxDeckGfxDrawChar(pGfx, cx, y, pText[i], color, scale);
        cx += adv;
        ++i;
    }
    return cx - x;
}

void
vmxDeckGfxDrawVuBarH
(
    vmxDeckGfx_t  *pGfx,
    int32_t        x,
    int32_t        y,
    int32_t        w,
    int32_t        h,
    vmxDeckUq115_t peak,
    vmxDeckUq115_t peakHold,
    uint16_t       bgColor
)
{
    if ((pGfx == NULL) || (w <= 0) || (h <= 0))
    {
        return;
    }

    vmxDeckGfxFillRect(pGfx, x, y, w, h, bgColor);

    int32_t fillW =
        (int32_t)(((uint32_t)vmxDeckUq115Clamp(peak) * (uint32_t)w) /
                  VMXDECK_UQ1_15_ONE);
    int32_t greenEnd = (w * 65) / 100;
    int32_t amberEnd = (w * 88) / 100;

    if (fillW > 0)
    {
        int32_t greenW = (fillW < greenEnd) ? fillW : greenEnd;
        vmxDeckGfxFillRect(pGfx, x, y, greenW, h, VMXDECK_COL_GREEN);

        if (fillW > greenEnd)
        {
            int32_t amberClamped = (fillW < amberEnd) ? fillW : amberEnd;
            vmxDeckGfxFillRect(
                pGfx, x + greenEnd, y, amberClamped - greenEnd, h,
                VMXDECK_COL_AMBER
            );
        }
        if (fillW > amberEnd)
        {
            vmxDeckGfxFillRect(
                pGfx, x + amberEnd, y, fillW - amberEnd, h, VMXDECK_COL_RED
            );
        }
    }

    /* Peak-hold marker tick. */
    int32_t holdX =
        (int32_t)(((uint32_t)vmxDeckUq115Clamp(peakHold) * (uint32_t)w) /
                  VMXDECK_UQ1_15_ONE);
    if (holdX > 1)
    {
        if (holdX > (w - 2))
        {
            holdX = w - 2;
        }
        vmxDeckGfxFillRect(pGfx, x + holdX, y, 2, h, VMXDECK_COL_WHITE);
    }
}

void
vmxDeckGfxDrawVuBarV
(
    vmxDeckGfx_t  *pGfx,
    int32_t        x,
    int32_t        y,
    int32_t        w,
    int32_t        h,
    vmxDeckUq115_t peak,
    vmxDeckUq115_t peakHold,
    uint16_t       bgColor
)
{
    if ((pGfx == NULL) || (w <= 0) || (h <= 0))
    {
        return;
    }

    vmxDeckGfxFillRect(pGfx, x, y, w, h, bgColor);

    int32_t fillH =
        (int32_t)(((uint32_t)vmxDeckUq115Clamp(peak) * (uint32_t)h) /
                  VMXDECK_UQ1_15_ONE);
    int32_t greenEnd = (h * 65) / 100;
    int32_t amberEnd = (h * 88) / 100;
    int32_t bottom   = y + h;

    if (fillH > 0)
    {
        int32_t greenH = (fillH < greenEnd) ? fillH : greenEnd;
        vmxDeckGfxFillRect(
            pGfx, x, bottom - greenH, w, greenH, VMXDECK_COL_GREEN
        );

        if (fillH > greenEnd)
        {
            int32_t amberClamped = (fillH < amberEnd) ? fillH : amberEnd;
            vmxDeckGfxFillRect(
                pGfx, x, bottom - amberClamped, w, amberClamped - greenEnd,
                VMXDECK_COL_AMBER
            );
        }
        if (fillH > amberEnd)
        {
            vmxDeckGfxFillRect(
                pGfx, x, bottom - fillH, w, fillH - amberEnd, VMXDECK_COL_RED
            );
        }
    }

    int32_t holdH =
        (int32_t)(((uint32_t)vmxDeckUq115Clamp(peakHold) * (uint32_t)h) /
                  VMXDECK_UQ1_15_ONE);
    if (holdH > 1)
    {
        if (holdH > (h - 2))
        {
            holdH = h - 2;
        }
        vmxDeckGfxFillRect(
            pGfx, x, bottom - holdH - 2, w, 2, VMXDECK_COL_WHITE
        );
    }
}
