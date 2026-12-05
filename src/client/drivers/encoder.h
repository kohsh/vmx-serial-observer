/**
 * @file encoder.h
 * @brief Hardware quadrature encoder (TIM3/TIM4) and debounced pushbutton (PB3/PB8) driver.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <vso/client_core/client_app.h>

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Global HAL handles for hardware quadrature timers. */
extern TIM_HandleTypeDef g_vsoEnc1Tim;
extern TIM_HandleTypeDef g_vsoEnc2Tim;

/** @brief Quadrature counts per mechanical detent (4 for standard EC11 full-cycle encoders). */
#define VSO_ENC_COUNTS_PER_DETENT   (4)

/** @brief Pushbutton debounce duration and long-press threshold in milliseconds. */
#define VSO_BTN_DEBOUNCE_MS         (20u)
#define VSO_BTN_LONG_PRESS_MS       (700u)

/** @brief Initializes TIM4 (Encoder 1), TIM3 (Encoder 2), and PB8/PB3 pushbuttons. */
bool vso_encoder_init(void);

/**
 * @brief Polls both encoders and pushbuttons, emitting semantic input events.
 *
 * Designed to be called periodically (e.g. every 10 ms) from `InputTask`.
 *
 * @param dt_ms      Elapsed milliseconds since last poll.
 * @param out_events Destination event array.
 * @param max_events Capacity of @p out_events.
 * @return Number of events written to @p out_events.
 */
size_t vso_encoder_poll(
    uint32_t           dt_ms,
    vso_input_event_t *out_events,
    size_t             max_events);

/** @} */ /* end of vso_client_drivers */
