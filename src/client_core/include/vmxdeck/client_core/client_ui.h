/**
 * @file client_ui.h
 * @brief Strip-buffered UI renderer with an LVGL-compatible flush boundary.
 *
 * The layout is late-bound: every coordinate is computed from the
 * @ref vmxDeckUiDisplaySpec_t in @ref vmxDeckUiTarget_t, so one build of
 * `vmxdeck::client_core` drives any panel from @ref VMXDECK_UI_MIN_WIDTH x
 * @ref VMXDECK_UI_MIN_HEIGHT up. The header, footer, font and card sizes are
 * fixed in pixels; the body reflows, showing more Mixer List rows on taller
 * panels (@ref vmxDeckUiMixerListRows()) and more Fader Bank columns on wider
 * ones (@ref vmxDeckUiFaderBankColumns()). The 320x240 reference layout is
 * pinned pixel-for-pixel by `ClientUiGoldenTest`.
 *
 * @addtogroup vmxdeck_client_ui
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vmxdeck/client_core/client_app.h>
#include <vmxdeck/client_core/client_proto.h>
#include <vmxdeck/client_core/client_state.h>
#include <vmxdeck/client_core/gfx.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Narrowest panel the reflowing layout supports, in pixels. */
#define VMXDECK_UI_MIN_WIDTH (240U)

/** @brief Shortest panel the reflowing layout supports, in pixels. */
#define VMXDECK_UI_MIN_HEIGHT (240U)

/** @brief Widest or tallest panel the layout accepts, in pixels. */
#define VMXDECK_UI_MAX_DIMENSION (1024U)

/** @brief Most strips a panel may have: one bit each in a `uint32_t` mask. */
#define VMXDECK_UI_MAX_STRIPS (32U)

/* ==== Types =============================================================== */

/**
 * @brief LVGL-compatible rectangular pixel flush callback.
 *
 * Coordinates are inclusive (`[x0..x1]`, `[y0..y1]`), matching ST7789
 * CASET/RASET and LVGL's `lv_area_t`. `pPixels` points to
 * `(x1 - x0 + 1) * (y1 - y0 + 1)` native RGB565 pixels.
 */
typedef void (*vmxDeckUiFlushFn_t)(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pPixels,
    void           *pUserData
);

/**
 * @brief Panel geometry the layout is computed from.
 *
 * Usually filled from the board's `<vmxdeck/board/spec.h>` constants. Check it
 * with @ref vmxDeckUiDisplaySpecIsValid().
 */
typedef struct vmxDeckUiDisplaySpec
{
    /** @brief Panel width in pixels, in drawing orientation. */
    uint16_t width;
    /** @brief Panel height in pixels, in drawing orientation. */
    uint16_t height;
    /** @brief Height of one strip buffer in pixels; divides `height`. */
    uint16_t stripHeight;
} vmxDeckUiDisplaySpec_t;

/** @brief Rendering configuration passed into `vmxDeckUiRender()`. */
typedef struct vmxDeckUiTarget
{
    /** @brief Panel geometry; selects the strip count and the layout. */
    vmxDeckUiDisplaySpec_t display;
    /**
     * @brief Primary strip buffer of `display.width * display.stripHeight`
     *        pixels.
     */
    uint16_t *pStripBufA;
    /** @brief Optional secondary ping-pong buffer (may be NULL). */
    uint16_t *pStripBufB;
    /** @brief Called once per rendered horizontal strip. */
    vmxDeckUiFlushFn_t pFlushFn;
    /** @brief Opaque pointer forwarded to `pFlushFn`. */
    void *pUserData;
} vmxDeckUiTarget_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Renders all strips selected by @p dirtyStripsMask and flushes each via
 *        @p pTarget.
 *
 * When `pTarget->pStripBufB` is provided, strips alternate between `pStripBufA`
 * and `pStripBufB` so DMA can transmit strip `N` while the CPU renders strip
 * `N + 1`.
 *
 * @param pTarget         Strip buffers and display flush callback.
 * @param pApp            Application mode, scroll, sleep, and settings state.
 * @param pState          Audio mirror snapshot (devices, sessions, peaks,
 *                        selection).
 * @param pDiag           Protocol and FreeRTOS diagnostics telemetry.
 * @param dirtyStripsMask Bitmask of strips `[0..vmxDeckUiStripCount()-1]` to
 *                        render; bits beyond the strip count are ignored.
 * @return Number of strips rendered and flushed (0 if `pTarget->display` is
 *         not valid).
 */
uint8_t vmxDeckUiRender(
    const vmxDeckUiTarget_t    *pTarget,
    const vmxDeckClientApp_t   *pApp,
    const vmxDeckClientState_t *pState,
    const vmxDeckClientDiag_t  *pDiag,
    uint32_t                    dirtyStripsMask
);

/**
 * @brief Returns the strip bitmask affected by peak-meter updates in @p mode.
 *
 * Allows 45-60 FPS peak animations by skipping static header/footer strips when
 * only audio peak levels changed. The mask covers the strips the mode's meters
 * overlap in the layout for @p pSpec (0 if @p pSpec is invalid).
 *
 * @param mode  Active application mode.
 * @param pSpec Panel geometry the layout is computed from.
 * @return Bitmask of strips to redraw when only peaks changed.
 */
uint32_t vmxDeckUiPeakDirtyMask(
    vmxDeckAppMode_t              mode,
    const vmxDeckUiDisplaySpec_t *pSpec
);

/**
 * @brief Checks that @p pSpec is a panel the layout can draw.
 *
 * Valid means: at least @ref VMXDECK_UI_MIN_WIDTH x @ref VMXDECK_UI_MIN_HEIGHT, at
 * most @ref VMXDECK_UI_MAX_DIMENSION each way, a non-zero `stripHeight` that
 * divides `height`, and at most @ref VMXDECK_UI_MAX_STRIPS strips.
 */
bool vmxDeckUiDisplaySpecIsValid(const vmxDeckUiDisplaySpec_t *pSpec);

/** @brief Number of strips covering the panel (0 if @p pSpec is invalid). */
uint8_t vmxDeckUiStripCount(const vmxDeckUiDisplaySpec_t *pSpec);

/** @brief Mask with one bit per strip (0 if @p pSpec is invalid). */
uint32_t vmxDeckUiAllStripsMask(const vmxDeckUiDisplaySpec_t *pSpec);

/**
 * @brief Mixer List rows that fit on the panel (0 if @p pSpec is invalid).
 *
 * Pass it to @ref vmxDeckClientAppSetViewport() so scrolling follows the layout.
 */
uint8_t vmxDeckUiMixerListRows(const vmxDeckUiDisplaySpec_t *pSpec);

/**
 * @brief Fader Bank columns that fit on the panel (0 if @p pSpec is invalid).
 *
 * Pass it to @ref vmxDeckClientAppSetViewport() so scrolling follows the layout.
 */
uint8_t vmxDeckUiFaderBankColumns(const vmxDeckUiDisplaySpec_t *pSpec);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_ui */
