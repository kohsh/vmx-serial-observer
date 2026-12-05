/**
 * @file gfx.h
 * @brief Lean, zero-allocation RGB565 strip-clipped 2D graphics primitives and bitmap text.
 *
 * @defgroup vso_client_ui Client Strip-Buffered Graphics & UI
 * @ingroup vso_client_core
 * @brief 320x240 landscape RGB565 strip renderer (10 x 24 px bands), ping-pong DMA flush
 *        abstraction (LVGL-compatible), 5x7 ASCII bitmap font, and multi-mode mixer views.
 * @{
 */
#pragma once

#include <vso/wire_protocol/vmx_serial_if.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Horizontal landscape display resolution in pixels. */
#define VSO_UI_WIDTH        (320u)
#define VSO_UI_HEIGHT       (240u)
#define VSO_UI_STRIP_H      (24u)
#define VSO_UI_STRIP_COUNT  (VSO_UI_HEIGHT / VSO_UI_STRIP_H)
#define VSO_UI_STRIP_PIXELS (VSO_UI_WIDTH * VSO_UI_STRIP_H)

/** @brief Converts 8-bit RGB components into native little-endian RGB565 (`R5G6B5`). */
#define VSO_RGB565(r, g, b) \
    ((uint16_t)((((uint16_t)(r) & 0xF8u) << 8) | (((uint16_t)(g) & 0xFCu) << 3) | ((uint16_t)(b) >> 3)))

/* ==== Dark Studio Mixer Palette (RGB565) ================================= */
#define VSO_COL_BG          VSO_RGB565(13,  17,  23)  /* #0d1117 */
#define VSO_COL_HEADER      VSO_RGB565(22,  33,  56)  /* #162138 */
#define VSO_COL_CARD        VSO_RGB565(22,  27,  34)  /* #161b22 */
#define VSO_COL_CARD_SEL    VSO_RGB565(30,  41,  59)  /* #1e293b */
#define VSO_COL_BORDER      VSO_RGB565(48,  54,  61)  /* #30363d */
#define VSO_COL_TRACK       VSO_RGB565(15,  23,  42)  /* #0f172a */
#define VSO_COL_TEXT        VSO_RGB565(240, 246, 252) /* #f0f6fc */
#define VSO_COL_TEXT_DIM    VSO_RGB565(139, 148, 158) /* #8b949e */
#define VSO_COL_CYAN        VSO_RGB565(56,  189, 248) /* #38bdf8 */
#define VSO_COL_INDIGO      VSO_RGB565(129, 140, 248) /* #818cf8 */
#define VSO_COL_GREEN       VSO_RGB565(52,  211, 153) /* #34d399 */
#define VSO_COL_GREEN_DARK  VSO_RGB565(6,   95,  70)  /* #065f46 */
#define VSO_COL_AMBER       VSO_RGB565(245, 158, 11)  /* #f59e0b */
#define VSO_COL_RED         VSO_RGB565(239, 68,  68)  /* #ef4444 */
#define VSO_COL_RED_DARK    VSO_RGB565(127, 29,  29)  /* #7f1d1d */
#define VSO_COL_WHITE       VSO_RGB565(255, 255, 255)
#define VSO_COL_BLACK       VSO_RGB565(0,   0,   0)

/** @brief Clipping context bound to one horizontal RGB565 strip buffer. */
typedef struct vso_gfx
{
    uint16_t *buf;     /**< Pointer to `width * strip_h` RGB565 pixels. */
    uint16_t  width;   /**< Full logical display width (`VSO_UI_WIDTH`). */
    uint16_t  strip_y; /**< Top Y coordinate of this strip in screen space. */
    uint16_t  strip_h; /**< Height of this strip in pixels (`VSO_UI_STRIP_H`). */
} vso_gfx_t;

/** @brief Initializes a strip-clipped graphics context. */
void vso_gfx_begin_strip(
    vso_gfx_t *g,
    uint16_t  *buf,
    uint16_t   width,
    uint16_t   strip_y,
    uint16_t   strip_h);

/** @brief Fills the entire active strip with a solid RGB565 color. */
void vso_gfx_clear(vso_gfx_t *g, uint16_t color);

/** @brief Draws a filled rectangle clipped to the active strip. */
void vso_gfx_fill_rect(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    uint16_t   color);

/** @brief Draws a 1-pixel hollow rectangle border clipped to the active strip. */
void vso_gfx_draw_rect(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    uint16_t   color);

/** @brief Draws a filled rectangle with 2-pixel chamfered/rounded corners. */
void vso_gfx_fill_round_rect(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    uint16_t   color);

/** @brief Draws a single 5x7 ASCII glyph scaled by @p scale (1, 2, or 3). */
void vso_gfx_draw_char(
    vso_gfx_t *g,
    int32_t    x,
    int32_t    y,
    char       ch,
    uint16_t   color,
    uint8_t    scale);

/**
 * @brief Draws a NUL-terminated ASCII string truncated cleanly to @p max_chars.
 * @return Horizontal advance in pixels.
 */
int32_t vso_gfx_draw_text(
    vso_gfx_t  *g,
    int32_t     x,
    int32_t     y,
    const char *text,
    size_t      max_chars,
    uint16_t    color,
    uint8_t     scale);

/** @brief Draws a horizontal live peak meter (green -> amber -> red) with peak-hold tick. */
void vso_gfx_draw_vu_bar_h(
    vso_gfx_t   *g,
    int32_t      x,
    int32_t      y,
    int32_t      w,
    int32_t      h,
    vso_uq1_15_t peak,
    vso_uq1_15_t peak_hold,
    uint16_t     bg_color);

/** @brief Draws a vertical live peak meter (bottom-up green -> amber -> red) with peak-hold tick. */
void vso_gfx_draw_vu_bar_v(
    vso_gfx_t   *g,
    int32_t      x,
    int32_t      y,
    int32_t      w,
    int32_t      h,
    vso_uq1_15_t peak,
    vso_uq1_15_t peak_hold,
    uint16_t     bg_color);

/** @brief Returns a 5-byte column bitmap for ASCII characters 0x20..0x7E. */
const uint8_t *vso_font5x7_glyph(char ch);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_ui */
