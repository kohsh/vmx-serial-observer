/**
 * @file client_ui.h
 * @brief Strip-buffered 320x240 landscape UI renderer with LVGL-compatible flush boundary.
 *
 * @addtogroup vso_client_ui
 * @{
 */
#pragma once

#include <vso/client_core/client_app.h>
#include <vso/client_core/client_proto.h>
#include <vso/client_core/client_state.h>
#include <vso/client_core/gfx.h>

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Bitmask covering all 10 horizontal 24-px strips of the 320x240 display. */
#define VSO_UI_ALL_STRIPS_MASK  ((uint16_t)((1u << VSO_UI_STRIP_COUNT) - 1u))

/**
 * @brief LVGL-compatible rectangular pixel flush callback.
 *
 * Coordinates are inclusive (`[x0..x1]`, `[y0..y1]`), matching ST7789 CASET/RASET and
 * LVGL's `lv_area_t`. `pixels` points to `(x1 - x0 + 1) * (y1 - y0 + 1)` native RGB565 pixels.
 */
typedef void (*vso_ui_flush_fn)(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pixels,
    void           *user_data);

/** @brief Rendering configuration passed into `vso_ui_render()`. */
typedef struct vso_ui_target
{
    uint16_t       *strip_buf_a; /**< Primary strip buffer (`VSO_UI_STRIP_PIXELS` uint16_t). */
    uint16_t       *strip_buf_b; /**< Optional secondary ping-pong buffer (may be NULL). */
    vso_ui_flush_fn flush_fn;    /**< Called once per rendered horizontal strip. */
    void           *user_data;   /**< Opaque pointer forwarded to `flush_fn`. */
} vso_ui_target_t;

/**
 * @brief Renders all strips selected by @p dirty_strips_mask and flushes each via @p target.
 *
 * When `target->strip_buf_b` is provided, strips alternate between `strip_buf_a` and
 * `strip_buf_b` so DMA can transmit strip `N` while the CPU renders strip `N + 1`.
 *
 * @param target            Strip buffers and display flush callback.
 * @param app               Application mode, scroll, sleep, and settings state.
 * @param state             Audio mirror snapshot (devices, sessions, peaks, selection).
 * @param diag              Protocol and FreeRTOS diagnostics telemetry.
 * @param dirty_strips_mask Bitmask of strips `[0..VSO_UI_STRIP_COUNT-1]` to render.
 * @return Number of strips rendered and flushed.
 */
uint8_t vso_ui_render(
    const vso_ui_target_t    *target,
    const vso_client_app_t   *app,
    const vso_client_state_t *state,
    const vso_client_diag_t  *diag,
    uint16_t                  dirty_strips_mask);

/**
 * @brief Returns the strip bitmask affected by peak-meter updates in @p mode.
 *
 * Allows 45-60 FPS peak animations by skipping static header/footer strips when only
 * audio peak levels changed.
 */
uint16_t vso_ui_peak_dirty_mask(vso_app_mode_t mode);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_ui */
