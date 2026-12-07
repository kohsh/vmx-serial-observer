/**
 * @file client_ui.h
 * @brief Strip-buffered 320x240 landscape UI renderer with LVGL-compatible
 *        flush boundary.
 *
 * @addtogroup vso_client_ui
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/client_core/gfx.h>

/* ==== Standard Library Includes =========================================== */

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Bitmask covering all 10 horizontal 24-px strips of the 320x240
 *        display.
 */
#define VSO_UI_ALL_STRIPS_MASK ((uint16_t)((1U << VSO_UI_STRIP_COUNT) - 1U))

/* ==== Types =============================================================== */

/**
 * @brief LVGL-compatible rectangular pixel flush callback.
 *
 * Coordinates are inclusive (`[x0..x1]`, `[y0..y1]`), matching ST7789
 * CASET/RASET and LVGL's `lv_area_t`. `pPixels` points to
 * `(x1 - x0 + 1) * (y1 - y0 + 1)` native RGB565 pixels.
 */
typedef void (*vsoUiFlushFn_t)(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pPixels,
    void           *pUserData
);

/** @brief Rendering configuration passed into `vsoUiRender()`. */
typedef struct vsoUiTarget
{
    /** @brief Primary strip buffer (`VSO_UI_STRIP_PIXELS` uint16_t). */
    uint16_t *pStripBufA;
    /** @brief Optional secondary ping-pong buffer (may be NULL). */
    uint16_t *pStripBufB;
    /** @brief Called once per rendered horizontal strip. */
    vsoUiFlushFn_t pFlushFn;
    /** @brief Opaque pointer forwarded to `pFlushFn`. */
    void *pUserData;
} vsoUiTarget_t;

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
 * @param dirtyStripsMask Bitmask of strips `[0..VSO_UI_STRIP_COUNT-1]` to
 *                        render.
 * @return Number of strips rendered and flushed.
 */
uint8_t vsoUiRender(
    const vsoUiTarget_t    *pTarget,
    const vsoClientApp_t   *pApp,
    const vsoClientState_t *pState,
    const vsoClientDiag_t  *pDiag,
    uint16_t                dirtyStripsMask
);

/**
 * @brief Returns the strip bitmask affected by peak-meter updates in @p mode.
 *
 * Allows 45-60 FPS peak animations by skipping static header/footer strips when
 * only audio peak levels changed.
 */
uint16_t vsoUiPeakDirtyMask(vsoAppMode_t mode);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_ui */
