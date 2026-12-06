/**
 * @file hal_timebase.h
 * @brief Opaque-handle dedicated hardware timer tick timebase interface (zero STM32 headers).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_types.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

/** @brief Opaque byte storage size for the concrete STM32 timebase HAL object. */
#define VSO_HAL_TIMEBASE_STORAGE_SIZE  (96u)

/** @brief Opaque handle representing an initialized HAL tick timebase timer. */
typedef struct vso_hal_timebase_handle vso_hal_timebase_handle_t;

/** @brief Caller-owned aligned storage for one opaque timebase instance (inside `vso_system_t`). */
typedef struct vso_hal_timebase_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_TIMEBASE_STORAGE_SIZE];
} vso_hal_timebase_storage_t;

/** @brief Platform-neutral configuration for the dedicated HAL tick timer. */
typedef struct vso_hal_timebase_config
{
    vso_timer_id_t timer;   /**< Hardware timer identifier (e.g. VSO_TIMER_11). */
    uint32_t       tick_hz; /**< Tick interrupt frequency in Hz (typically 1000). */
} vso_hal_timebase_config_t;

/**
 * @brief Board-provided hook supplying caller-owned timebase storage and configuration.
 *
 * Allows the STM32CubeF4 `HAL_InitTick` / `HAL_SuspendTick` / `HAL_ResumeTick` hooks inside
 * `hal_timebase.c` to operate with zero global state in the HAL layer.
 */
bool vso_board_get_timebase(
    vso_hal_timebase_storage_t **out_storage,
    vso_hal_timebase_config_t   *out_cfg);

/** @brief Handles the hardware timer update interrupt for @p storage. */
void vso_hal_timebase_irq_handler(vso_hal_timebase_storage_t *storage);

/** @} */ /* end of vso_stm32_hal */
