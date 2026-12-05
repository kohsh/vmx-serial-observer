/**
 * @file gfx.c
 * @brief Strip-clipped RGB565 2D graphics primitives and VU meter widgets.
 */
#include <vso/client_core/gfx.h>

void vso_gfx_begin_strip(
    vso_gfx_t *g,
    uint16_t  *buf,
    uint16_t   width,
    uint16_t   strip_y,
    uint16_t   strip_h)
{
    g->buf     = buf;
    g->width   = width;
    g->strip_y = strip_y;
    g->strip_h = strip_h;
}

void vso_gfx_clear(vso_gfx_t *g, uint16_t color)
{
    if (g == NULL || g->buf == NULL)
    {
        return;
    }
    size_t count = (size_t)g->width * (size_t)g->strip_h;
    for (size_t i = 0u; i < count; ++i)
    {
        g->buf[i] = color;
    }
}

void vso_gfx_fill_rect(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    uint16_t   color)
{
    if (g == NULL || g->buf == NULL || w <= 0 || h <= 0)
    {
        return;
    }

    int32_t x0 = x;
    int32_t x1 = x + w;
    int32_t y0 = y;
    int32_t y1 = y + h;

    int32_t sy0 = (int32_t)g->strip_y;
    int32_t sy1 = sy0 + (int32_t)g->strip_h;

    if (x0 < 0)
    {
        x0 = 0;
    }
    if (x1 > (int32_t)g->width)
    {
        x1 = (int32_t)g->width;
    }
    if (y0 < sy0)
    {
        y0 = sy0;
    }
    if (y1 > sy1)
    {
        y1 = sy1;
    }

    if (x0 >= x1 || y0 >= y1)
    {
        return;
    }

    for (int32_t py = y0; py < y1; ++py)
    {
        uint16_t *row = g->buf + (size_t)(py - sy0) * (size_t)g->width;
        for (int32_t px = x0; px < x1; ++px)
        {
            row[px] = color;
        }
    }
}

void vso_gfx_draw_rect(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    uint16_t   color)
{
    if (w <= 0 || h <= 0)
    {
        return;
    }
    vso_gfx_fill_rect(g, x, y, w, 1, color);
    vso_gfx_fill_rect(g, x, y + h - 1, w, 1, color);
    if (h > 2)
    {
        vso_gfx_fill_rect(g, x, y + 1, 1, h - 2, color);
        vso_gfx_fill_rect(g, x + w - 1, y + 1, 1, h - 2, color);
    }
}

void vso_gfx_fill_round_rect(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    uint16_t   color)
{
    if (w <= 4 || h <= 4)
    {
        vso_gfx_fill_rect(g, x, y, w, h, color);
        return;
    }
    vso_gfx_fill_rect(g, x + 2, y, w - 4, 1, color);
    vso_gfx_fill_rect(g, x + 1, y + 1, w - 2, 1, color);
    vso_gfx_fill_rect(g, x, y + 2, w, h - 4, color);
    vso_gfx_fill_rect(g, x + 1, y + h - 2, w - 2, 1, color);
    vso_gfx_fill_rect(g, x + 2, y + h - 1, w - 4, 1, color);
}

void vso_gfx_draw_char(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    char       ch,
    uint16_t   color,
    uint8_t    scale)
{
    if (g == NULL || g->buf == NULL || scale == 0u)
    {
        return;
    }

    int32_t char_h = 7 * (int32_t)scale;
    int32_t sy0    = (int32_t)g->strip_y;
    int32_t sy1    = sy0 + (int32_t)g->strip_h;
    if (y + char_h <= sy0 || y >= sy1)
    {
        return;
    }

    const uint8_t *cols = vso_font5x7_glyph(ch);
    for (int32_t c = 0; c < 5; ++c)
    {
        uint8_t bits = cols[c];
        if (bits == 0u)
        {
            continue;
        }
        int32_t px = x + c * (int32_t)scale;
        for (int32_t r = 0; r < 7; ++r)
        {
            if ((bits & (1u << r)) != 0u)
            {
                vso_gfx_fill_rect(g, px, y + r * (int32_t)scale, (int32_t)scale, (int32_t)scale, color);
            }
        }
    }
}

int32_t vso_gfx_draw_text(
    vso_gfx_t  *g,
    int32_t     x,
    int32_t     y,
    const char *text,
    size_t      max_chars,
    uint16_t    color,
    uint8_t     scale)
{
    if (g == NULL || text == NULL || scale == 0u)
    {
        return 0;
    }

    int32_t adv = 6 * (int32_t)scale;
    int32_t cx  = x;
    size_t  i   = 0u;
    while (text[i] != '\0' && (max_chars == 0u || i < max_chars))
    {
        vso_gfx_draw_char(g, cx, y, text[i], color, scale);
        cx += adv;
        ++i;
    }
    return cx - x;
}

void vso_gfx_draw_vu_bar_h(
    vso_gfx_t   *g,
    int32_t      x,
    int32_t      y,
    int32_t      w,
    int32_t      h,
    vso_uq1_15_t peak,
    vso_uq1_15_t peak_hold,
    uint16_t     bg_color)
{
    if (g == NULL || w <= 0 || h <= 0)
    {
        return;
    }

    vso_gfx_fill_rect(g, x, y, w, h, bg_color);

    int32_t fill_w = (int32_t)(((uint32_t)vso_uq1_15_clamp(peak) * (uint32_t)w) / VSO_UQ1_15_ONE);
    int32_t green_end = (w * 65) / 100;
    int32_t amber_end = (w * 88) / 100;

    if (fill_w > 0)
    {
        int32_t g_w = (fill_w < green_end) ? fill_w : green_end;
        vso_gfx_fill_rect(g, x, y, g_w, h, VSO_COL_GREEN);

        if (fill_w > green_end)
        {
            int32_t a_end = (fill_w < amber_end) ? fill_w : amber_end;
            vso_gfx_fill_rect(g, x + green_end, y, a_end - green_end, h, VSO_COL_AMBER);
        }
        if (fill_w > amber_end)
        {
            vso_gfx_fill_rect(g, x + amber_end, y, fill_w - amber_end, h, VSO_COL_RED);
        }
    }

    /* Peak-hold marker tick. */
    int32_t hold_x = (int32_t)(((uint32_t)vso_uq1_15_clamp(peak_hold) * (uint32_t)w) / VSO_UQ1_15_ONE);
    if (hold_x > 1)
    {
        if (hold_x > w - 2)
        {
            hold_x = w - 2;
        }
        vso_gfx_fill_rect(g, x + hold_x, y, 2, h, VSO_COL_WHITE);
    }
}

void vso_gfx_draw_vu_bar_v(
    vso_gfx_t   *g,
    int32_t      x,
    int32_t      y,
    int32_t      w,
    int32_t      h,
    vso_uq1_15_t peak,
    vso_uq1_15_t peak_hold,
    uint16_t     bg_color)
{
    if (g == NULL || w <= 0 || h <= 0)
    {
        return;
    }

    vso_gfx_fill_rect(g, x, y, w, h, bg_color);

    int32_t fill_h    = (int32_t)(((uint32_t)vso_uq1_15_clamp(peak) * (uint32_t)h) / VSO_UQ1_15_ONE);
    int32_t green_end = (h * 65) / 100;
    int32_t amber_end = (h * 88) / 100;
    int32_t bottom    = y + h;

    if (fill_h > 0)
    {
        int32_t g_h = (fill_h < green_end) ? fill_h : green_end;
        vso_gfx_fill_rect(g, x, bottom - g_h, w, g_h, VSO_COL_GREEN);

        if (fill_h > green_end)
        {
            int32_t a_end = (fill_h < amber_end) ? fill_h : amber_end;
            vso_gfx_fill_rect(g, x, bottom - a_end, w, a_end - green_end, VSO_COL_AMBER);
        }
        if (fill_h > amber_end)
        {
            vso_gfx_fill_rect(g, x, bottom - fill_h, w, fill_h - amber_end, VSO_COL_RED);
        }
    }

    int32_t hold_h = (int32_t)(((uint32_t)vso_uq1_15_clamp(peak_hold) * (uint32_t)h) / VSO_UQ1_15_ONE);
    if (hold_h > 1)
    {
        if (hold_h > h - 2)
        {
            hold_h = h - 2;
        }
        vso_gfx_fill_rect(g, x, bottom - hold_h - 2, w, 2, VSO_COL_WHITE);
    }
}
