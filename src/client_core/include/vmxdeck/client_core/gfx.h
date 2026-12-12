/**
 * @file gfx.h
 * @brief Lean, zero-allocation RGB565 strip-clipped 2D graphics primitives and
 *        bitmap text.
 *
 * @defgroup vmxdeck_client_ui Client Strip-Buffered Graphics & UI
 * @ingroup vmxdeck_client_core
 * @brief RGB565 strip renderer for any panel size, ping-pong DMA flush
 *        abstraction (LVGL-compatible), 5x7 ASCII bitmap font, and
 *        multi-mode mixer views laid out from a @ref vmxDeckUiDisplaySpec_t.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vmxdeck/wire_protocol/vmx_serial_if.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @name Dark Studio Mixer Palette (RGB565)
 * @{
 */
#define VMXDECK_COL_BG         VMXDECK_RGB565(13U, 17U, 23U)    /* #0d1117 */
#define VMXDECK_COL_HEADER     VMXDECK_RGB565(22U, 33U, 56U)    /* #162138 */
#define VMXDECK_COL_CARD       VMXDECK_RGB565(22U, 27U, 34U)    /* #161b22 */
#define VMXDECK_COL_CARD_SEL   VMXDECK_RGB565(30U, 41U, 59U)    /* #1e293b */
#define VMXDECK_COL_BORDER     VMXDECK_RGB565(48U, 54U, 61U)    /* #30363d */
#define VMXDECK_COL_TRACK      VMXDECK_RGB565(15U, 23U, 42U)    /* #0f172a */
#define VMXDECK_COL_TEXT       VMXDECK_RGB565(240U, 246U, 252U) /* #f0f6fc */
#define VMXDECK_COL_TEXT_DIM   VMXDECK_RGB565(139U, 148U, 158U) /* #8b949e */
#define VMXDECK_COL_CYAN       VMXDECK_RGB565(56U, 189U, 248U)  /* #38bdf8 */
#define VMXDECK_COL_INDIGO     VMXDECK_RGB565(129U, 140U, 248U) /* #818cf8 */
#define VMXDECK_COL_GREEN      VMXDECK_RGB565(52U, 211U, 153U)  /* #34d399 */
#define VMXDECK_COL_GREEN_DARK VMXDECK_RGB565(6U, 95U, 70U)     /* #065f46 */
#define VMXDECK_COL_AMBER      VMXDECK_RGB565(245U, 158U, 11U)  /* #f59e0b */
#define VMXDECK_COL_RED        VMXDECK_RGB565(239U, 68U, 68U)   /* #ef4444 */
#define VMXDECK_COL_RED_DARK   VMXDECK_RGB565(127U, 29U, 29U)   /* #7f1d1d */
#define VMXDECK_COL_WHITE      VMXDECK_RGB565(255U, 255U, 255U)
#define VMXDECK_COL_BLACK      VMXDECK_RGB565(0U, 0U, 0U)
/** @} */

/* ==== Macros ============================================================== */

/**
 * @brief Converts 8-bit RGB components into native little-endian RGB565
 *        (`R5G6B5`).
 */
#define VMXDECK_RGB565(r, g, b)                                                \
    ((uint16_t)(((((uint32_t)(r)) & 0xF8U) << 8U) |                            \
                ((((uint32_t)(g)) & 0xFCU) << 3U) | (((uint32_t)(b)) >> 3U)))

/* ==== Types =============================================================== */

/** @brief Clipping context bound to one horizontal RGB565 strip buffer. */
typedef struct vmxDeckGfx
{
    /** @brief Pointer to `width * stripH` RGB565 pixels. */
    uint16_t *pBuf;
    /** @brief Full logical display width in pixels. */
    uint16_t width;
    /** @brief Top Y coordinate of this strip in screen space. */
    uint16_t stripY;
    /** @brief Height of this strip in pixels. */
    uint16_t stripH;
} vmxDeckGfx_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Initializes a strip-clipped graphics context. */
void vmxDeckGfxBeginStrip(
    vmxDeckGfx_t *pGfx,
    uint16_t     *pBuf,
    uint16_t      width,
    uint16_t      stripY,
    uint16_t      stripH
);

/** @brief Fills the entire active strip with a solid RGB565 color. */
void vmxDeckGfxClear(vmxDeckGfx_t *pGfx, uint16_t color);

/** @brief Draws a filled rectangle clipped to the active strip. */
void vmxDeckGfxFillRect(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    int32_t       w,
    int32_t       h,
    uint16_t      color
);

/**
 * @brief Draws a 1-pixel hollow rectangle border clipped to the active strip.
 */
void vmxDeckGfxDrawRect(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    int32_t       w,
    int32_t       h,
    uint16_t      color
);

/** @brief Draws a filled rectangle with 2-pixel chamfered/rounded corners. */
void vmxDeckGfxFillRoundRect(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    int32_t       w,
    int32_t       h,
    uint16_t      color
);

/** @brief Draws a single 5x7 ASCII glyph scaled by @p scale (1, 2, or 3). */
void vmxDeckGfxDrawChar(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    char          ch,
    uint16_t      color,
    uint8_t       scale
);

/**
 * @brief Draws a NUL-terminated ASCII string truncated cleanly to @p maxChars.
 * @return Horizontal advance in pixels.
 */
int32_t vmxDeckGfxDrawText(
    vmxDeckGfx_t *pGfx,
    int32_t       x,
    int32_t       y,
    const char   *pText,
    size_t        maxChars,
    uint16_t      color,
    uint8_t       scale
);

/**
 * @brief Draws a horizontal live peak meter (green -> amber -> red) with
 *        peak-hold tick.
 */
void vmxDeckGfxDrawVuBarH(
    vmxDeckGfx_t  *pGfx,
    int32_t        x,
    int32_t        y,
    int32_t        w,
    int32_t        h,
    vmxDeckUq115_t peak,
    vmxDeckUq115_t peakHold,
    uint16_t       bgColor
);

/**
 * @brief Draws a vertical live peak meter (bottom-up green -> amber -> red)
 *        with peak-hold tick.
 */
void vmxDeckGfxDrawVuBarV(
    vmxDeckGfx_t  *pGfx,
    int32_t        x,
    int32_t        y,
    int32_t        w,
    int32_t        h,
    vmxDeckUq115_t peak,
    vmxDeckUq115_t peakHold,
    uint16_t       bgColor
);

/** @brief Returns a 5-byte column bitmap for ASCII characters 0x20..0x7E. */
const uint8_t *vmxDeckFont5x7Glyph(char ch);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_ui */
