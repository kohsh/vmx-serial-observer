/**
 * @file spec.h
 * @brief Display geometry of the WeAct STM32F411CE Black Pill board package.
 *
 * Part of the toolchain-agnostic `vmxdeck::board_spec` interface library. This
 * header holds only plain constants (no HAL, OS or driver types), so the
 * firmware and native host targets such as `client_front_panel_sim` read the
 * same values for the selected `VMXDECK_BOARD`.
 *
 * @defgroup vmxdeck_board_spec Board Display Specification
 * @ingroup vmxdeck_client_firmware
 * @brief Panel resolution and strip-buffer geometry owned by the active board.
 * @{
 */
#pragma once

/* ==== Defines ============================================================= */

/** @brief Panel width in pixels, in the orientation the UI draws in. */
#define VMXDECK_BOARD_DISPLAY_WIDTH (320U)

/** @brief Panel height in pixels, in the orientation the UI draws in. */
#define VMXDECK_BOARD_DISPLAY_HEIGHT (240U)

/**
 * @brief Height in pixels of one RGB565 strip buffer.
 *
 * Must divide @ref VMXDECK_BOARD_DISPLAY_HEIGHT exactly.
 */
#define VMXDECK_BOARD_DISPLAY_STRIP_H (24U)

/** @brief Number of strips covering the panel. */
#define VMXDECK_BOARD_DISPLAY_STRIP_COUNT                                      \
    (VMXDECK_BOARD_DISPLAY_HEIGHT / VMXDECK_BOARD_DISPLAY_STRIP_H)

/** @brief Pixels in one strip buffer. */
#define VMXDECK_BOARD_DISPLAY_STRIP_PIXELS                                     \
    (VMXDECK_BOARD_DISPLAY_WIDTH * VMXDECK_BOARD_DISPLAY_STRIP_H)

/** @} */
