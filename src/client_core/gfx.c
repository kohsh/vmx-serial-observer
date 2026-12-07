/**
 * @file gfx.c
 * @brief Strip-clipped RGB565 2D graphics primitives and VU meter widgets.
 */

/* ==== Application Includes ================================================ */

#include <vso/client_core/gfx.h>

/* ==== Public Function Implementations ===================================== */

void
vsoGfxBeginStrip
(
    vsoGfx_t *pGfx,
    uint16_t *pBuf,
    uint16_t  width,
    uint16_t  stripY,
    uint16_t  stripH
)
{
    pGfx->pBuf   = pBuf;
    pGfx->width  = width;
    pGfx->stripY = stripY;
    pGfx->stripH = stripH;
}

void
vsoGfxClear
(
    vsoGfx_t *pGfx,
    uint16_t  color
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
vsoGfxFillRect
(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    int32_t   w,
    int32_t   h,
    uint16_t  color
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
vsoGfxDrawRect
(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    int32_t   w,
    int32_t   h,
    uint16_t  color
)
{
    if ((w <= 0) || (h <= 0))
    {
        return;
    }
    vsoGfxFillRect(pGfx, x, y, w, 1, color);
    vsoGfxFillRect(pGfx, x, y + h - 1, w, 1, color);
    if (h > 2)
    {
        vsoGfxFillRect(pGfx, x, y + 1, 1, h - 2, color);
        vsoGfxFillRect(pGfx, x + w - 1, y + 1, 1, h - 2, color);
    }
}

void
vsoGfxFillRoundRect
(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    int32_t   w,
    int32_t   h,
    uint16_t  color
)
{
    if ((w <= 4) || (h <= 4))
    {
        vsoGfxFillRect(pGfx, x, y, w, h, color);
        return;
    }
    vsoGfxFillRect(pGfx, x + 2, y, w - 4, 1, color);
    vsoGfxFillRect(pGfx, x + 1, y + 1, w - 2, 1, color);
    vsoGfxFillRect(pGfx, x, y + 2, w, h - 4, color);
    vsoGfxFillRect(pGfx, x + 1, y + h - 2, w - 2, 1, color);
    vsoGfxFillRect(pGfx, x + 2, y + h - 1, w - 4, 1, color);
}

void
vsoGfxDrawChar
(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    char      ch,
    uint16_t  color,
    uint8_t   scale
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

    const uint8_t *pCols = vsoFont5x7Glyph(ch);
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
                vsoGfxFillRect(
                    pGfx, px, y + (r * (int32_t)scale), (int32_t)scale,
                    (int32_t)scale, color
                );
            }
        }
    }
}

int32_t
vsoGfxDrawText
(
    vsoGfx_t   *pGfx,
    int32_t     x,
    int32_t     y,
    const char *pText,
    size_t      maxChars,
    uint16_t    color,
    uint8_t     scale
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
        vsoGfxDrawChar(pGfx, cx, y, pText[i], color, scale);
        cx += adv;
        ++i;
    }
    return cx - x;
}

void
vsoGfxDrawVuBarH
(
    vsoGfx_t  *pGfx,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    vsoUq115_t peak,
    vsoUq115_t peakHold,
    uint16_t   bgColor
)
{
    if ((pGfx == NULL) || (w <= 0) || (h <= 0))
    {
        return;
    }

    vsoGfxFillRect(pGfx, x, y, w, h, bgColor);

    int32_t fillW    = (int32_t)(((uint32_t)vsoUq115Clamp(peak) * (uint32_t)w) /
                                 VSO_UQ1_15_ONE);
    int32_t greenEnd = (w * 65) / 100;
    int32_t amberEnd = (w * 88) / 100;

    if (fillW > 0)
    {
        int32_t greenW = (fillW < greenEnd) ? fillW : greenEnd;
        vsoGfxFillRect(pGfx, x, y, greenW, h, VSO_COL_GREEN);

        if (fillW > greenEnd)
        {
            int32_t amberClamped = (fillW < amberEnd) ? fillW : amberEnd;
            vsoGfxFillRect(
                pGfx, x + greenEnd, y, amberClamped - greenEnd, h, VSO_COL_AMBER
            );
        }
        if (fillW > amberEnd)
        {
            vsoGfxFillRect(
                pGfx, x + amberEnd, y, fillW - amberEnd, h, VSO_COL_RED
            );
        }
    }

    /* Peak-hold marker tick. */
    int32_t holdX =
        (int32_t)(((uint32_t)vsoUq115Clamp(peakHold) * (uint32_t)w) /
                  VSO_UQ1_15_ONE);
    if (holdX > 1)
    {
        if (holdX > (w - 2))
        {
            holdX = w - 2;
        }
        vsoGfxFillRect(pGfx, x + holdX, y, 2, h, VSO_COL_WHITE);
    }
}

void
vsoGfxDrawVuBarV
(
    vsoGfx_t  *pGfx,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    vsoUq115_t peak,
    vsoUq115_t peakHold,
    uint16_t   bgColor
)
{
    if ((pGfx == NULL) || (w <= 0) || (h <= 0))
    {
        return;
    }

    vsoGfxFillRect(pGfx, x, y, w, h, bgColor);

    int32_t fillH    = (int32_t)(((uint32_t)vsoUq115Clamp(peak) * (uint32_t)h) /
                                 VSO_UQ1_15_ONE);
    int32_t greenEnd = (h * 65) / 100;
    int32_t amberEnd = (h * 88) / 100;
    int32_t bottom   = y + h;

    if (fillH > 0)
    {
        int32_t greenH = (fillH < greenEnd) ? fillH : greenEnd;
        vsoGfxFillRect(pGfx, x, bottom - greenH, w, greenH, VSO_COL_GREEN);

        if (fillH > greenEnd)
        {
            int32_t amberClamped = (fillH < amberEnd) ? fillH : amberEnd;
            vsoGfxFillRect(
                pGfx, x, bottom - amberClamped, w, amberClamped - greenEnd,
                VSO_COL_AMBER
            );
        }
        if (fillH > amberEnd)
        {
            vsoGfxFillRect(
                pGfx, x, bottom - fillH, w, fillH - amberEnd, VSO_COL_RED
            );
        }
    }

    int32_t holdH =
        (int32_t)(((uint32_t)vsoUq115Clamp(peakHold) * (uint32_t)h) /
                  VSO_UQ1_15_ONE);
    if (holdH > 1)
    {
        if (holdH > (h - 2))
        {
            holdH = h - 2;
        }
        vsoGfxFillRect(pGfx, x, bottom - holdH - 2, w, 2, VSO_COL_WHITE);
    }
}
