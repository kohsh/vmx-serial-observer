/**
 * @file gfx.h
 * @brief Lean, zero-allocation RGB565 strip-clipped 2D graphics primitives and
 *        bitmap text.
 *
 * @defgroup vso_client_ui Client Strip-Buffered Graphics & UI
 * @ingroup vso_client_core
 * @brief 320x240 landscape RGB565 strip renderer (10 x 24 px bands), ping-pong
 *        DMA flush abstraction (LVGL-compatible), 5x7 ASCII bitmap font, and
 *        multi-mode mixer views.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vso/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Horizontal landscape display resolution in pixels. */
#define VSO_UI_WIDTH        (320U)
#define VSO_UI_HEIGHT       (240U)
#define VSO_UI_STRIP_H      (24U)
#define VSO_UI_STRIP_COUNT  (VSO_UI_HEIGHT / VSO_UI_STRIP_H)
#define VSO_UI_STRIP_PIXELS (VSO_UI_WIDTH * VSO_UI_STRIP_H)

/**
 * @name Dark Studio Mixer Palette (RGB565)
 * @{
 */
#define VSO_COL_BG         VSO_RGB565(13U, 17U, 23U)    /* #0d1117 */
#define VSO_COL_HEADER     VSO_RGB565(22U, 33U, 56U)    /* #162138 */
#define VSO_COL_CARD       VSO_RGB565(22U, 27U, 34U)    /* #161b22 */
#define VSO_COL_CARD_SEL   VSO_RGB565(30U, 41U, 59U)    /* #1e293b */
#define VSO_COL_BORDER     VSO_RGB565(48U, 54U, 61U)    /* #30363d */
#define VSO_COL_TRACK      VSO_RGB565(15U, 23U, 42U)    /* #0f172a */
#define VSO_COL_TEXT       VSO_RGB565(240U, 246U, 252U) /* #f0f6fc */
#define VSO_COL_TEXT_DIM   VSO_RGB565(139U, 148U, 158U) /* #8b949e */
#define VSO_COL_CYAN       VSO_RGB565(56U, 189U, 248U)  /* #38bdf8 */
#define VSO_COL_INDIGO     VSO_RGB565(129U, 140U, 248U) /* #818cf8 */
#define VSO_COL_GREEN      VSO_RGB565(52U, 211U, 153U)  /* #34d399 */
#define VSO_COL_GREEN_DARK VSO_RGB565(6U, 95U, 70U)     /* #065f46 */
#define VSO_COL_AMBER      VSO_RGB565(245U, 158U, 11U)  /* #f59e0b */
#define VSO_COL_RED        VSO_RGB565(239U, 68U, 68U)   /* #ef4444 */
#define VSO_COL_RED_DARK   VSO_RGB565(127U, 29U, 29U)   /* #7f1d1d */
#define VSO_COL_WHITE      VSO_RGB565(255U, 255U, 255U)
#define VSO_COL_BLACK      VSO_RGB565(0U, 0U, 0U)
/** @} */

/* ==== Macros ============================================================== */

/**
 * @brief Converts 8-bit RGB components into native little-endian RGB565
 *        (`R5G6B5`).
 */
#define VSO_RGB565(r, g, b)                                                    \
    ((uint16_t)(((((uint32_t)(r)) & 0xF8U) << 8U) |                            \
                ((((uint32_t)(g)) & 0xFCU) << 3U) | (((uint32_t)(b)) >> 3U)))

/* ==== Types =============================================================== */

/** @brief Clipping context bound to one horizontal RGB565 strip buffer. */
typedef struct vsoGfx
{
    /** @brief Pointer to `width * stripH` RGB565 pixels. */
    uint16_t *pBuf;
    /** @brief Full logical display width (`VSO_UI_WIDTH`). */
    uint16_t width;
    /** @brief Top Y coordinate of this strip in screen space. */
    uint16_t stripY;
    /** @brief Height of this strip in pixels (`VSO_UI_STRIP_H`). */
    uint16_t stripH;
} vsoGfx_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Initializes a strip-clipped graphics context. */
void vsoGfxBeginStrip(
    vsoGfx_t *pGfx,
    uint16_t *pBuf,
    uint16_t  width,
    uint16_t  stripY,
    uint16_t  stripH
);

/** @brief Fills the entire active strip with a solid RGB565 color. */
void vsoGfxClear(vsoGfx_t *pGfx, uint16_t color);

/** @brief Draws a filled rectangle clipped to the active strip. */
void vsoGfxFillRect(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    int32_t   w,
    int32_t   h,
    uint16_t  color
);

/**
 * @brief Draws a 1-pixel hollow rectangle border clipped to the active strip.
 */
void vsoGfxDrawRect(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    int32_t   w,
    int32_t   h,
    uint16_t  color
);

/** @brief Draws a filled rectangle with 2-pixel chamfered/rounded corners. */
void vsoGfxFillRoundRect(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    int32_t   w,
    int32_t   h,
    uint16_t  color
);

/** @brief Draws a single 5x7 ASCII glyph scaled by @p scale (1, 2, or 3). */
void vsoGfxDrawChar(
    vsoGfx_t *pGfx,
    int32_t   x,
    int32_t   y,
    char      ch,
    uint16_t  color,
    uint8_t   scale
);

/**
 * @brief Draws a NUL-terminated ASCII string truncated cleanly to @p maxChars.
 * @return Horizontal advance in pixels.
 */
int32_t vsoGfxDrawText(
    vsoGfx_t   *pGfx,
    int32_t     x,
    int32_t     y,
    const char *pText,
    size_t      maxChars,
    uint16_t    color,
    uint8_t     scale
);

/**
 * @brief Draws a horizontal live peak meter (green -> amber -> red) with
 *        peak-hold tick.
 */
void vsoGfxDrawVuBarH(
    vsoGfx_t  *pGfx,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    vsoUq115_t peak,
    vsoUq115_t peakHold,
    uint16_t   bgColor
);

/**
 * @brief Draws a vertical live peak meter (bottom-up green -> amber -> red)
 *        with peak-hold tick.
 */
void vsoGfxDrawVuBarV(
    vsoGfx_t  *pGfx,
    int32_t    x,
    int32_t    y,
    int32_t    w,
    int32_t    h,
    vsoUq115_t peak,
    vsoUq115_t peakHold,
    uint16_t   bgColor
);

/** @brief Returns a 5-byte column bitmap for ASCII characters 0x20..0x7E. */
const uint8_t *vsoFont5x7Glyph(char ch);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_ui */
