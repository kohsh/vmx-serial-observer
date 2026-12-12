/**
 * @file display_types.h
 * @brief Panel-agnostic display configuration types shared by display drivers.
 *
 * Callers describe *what* they want (orientation, pixel format), and each
 * display driver privately translates that into its controller's register
 * values. Board configuration therefore never carries raw controller register
 * bytes.
 *
 * Every enum starts at `1` so a zero-initialized config is rejected by the
 * driver rather than silently picking a default.
 *
 * @addtogroup vmxdeck_client_drivers
 * @{
 */
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Logical panel orientation as seen by the viewer.
 *
 * `LANDSCAPE` and `PORTRAIT` are the panel's natural landscape and portrait
 * scan directions. The `_INVERTED` variants rotate the image by 180 degrees
 * (e.g. for a panel mounted upside down).
 */
typedef enum vmxDeckDisplayOrientation
{
    VMXDECK_DISPLAY_ORIENTATION_PORTRAIT           = 1, /**< 0 degrees. */
    VMXDECK_DISPLAY_ORIENTATION_LANDSCAPE          = 2, /**< 90 degrees. */
    VMXDECK_DISPLAY_ORIENTATION_PORTRAIT_INVERTED  = 3, /**< 180 degrees. */
    VMXDECK_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED = 4, /**< 270 degrees. */
} vmxDeckDisplayOrientation_t;

/** @brief Pixel format of the frame data the caller flushes to the panel. */
typedef enum vmxDeckDisplayPixelFormat
{
    VMXDECK_DISPLAY_PIXEL_FORMAT_RGB565 = 1, /**< 16 bits per pixel, 5-6-5. */
} vmxDeckDisplayPixelFormat_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_drivers */
