/**
 * @file spec.h
 * @brief Display geometry of the WeAct STM32F411CE Black Pill board package.
 *
 * Part of the toolchain-agnostic `vso::board_spec` interface library. This
 * header holds only plain constants (no HAL, OS or driver types), so the
 * firmware and native host targets such as `client_front_panel_sim` read the
 * same values for the selected `VSO_BOARD`.
 *
 * @defgroup vso_board_spec Board Display Specification
 * @ingroup vso_client_firmware
 * @brief Panel resolution and strip-buffer geometry owned by the active board.
 * @{
 */
#pragma once

/* ==== Defines ============================================================= */

/** @brief Panel width in pixels, in the orientation the UI draws in. */
#define VSO_BOARD_DISPLAY_WIDTH (320U)

/** @brief Panel height in pixels, in the orientation the UI draws in. */
#define VSO_BOARD_DISPLAY_HEIGHT (240U)

/**
 * @brief Height in pixels of one RGB565 strip buffer.
 *
 * Must divide @ref VSO_BOARD_DISPLAY_HEIGHT exactly.
 */
#define VSO_BOARD_DISPLAY_STRIP_H (24U)

/** @brief Number of strips covering the panel. */
#define VSO_BOARD_DISPLAY_STRIP_COUNT                                          \
    (VSO_BOARD_DISPLAY_HEIGHT / VSO_BOARD_DISPLAY_STRIP_H)

/** @brief Pixels in one strip buffer. */
#define VSO_BOARD_DISPLAY_STRIP_PIXELS                                         \
    (VSO_BOARD_DISPLAY_WIDTH * VSO_BOARD_DISPLAY_STRIP_H)

/** @} */
