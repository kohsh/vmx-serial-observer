/**
 * @file timebase.h
 * @brief Opaque-handle dedicated hardware timer tick timebase interface.
 *
 * @addtogroup vso_hal
 * @{
 */
#pragma once

#include <vso/hal/types.h>

#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Opaque byte storage size for one platform timebase HAL instance. */
#define VSO_HAL_TIMEBASE_STORAGE_SIZE  (96u)

/** @brief Opaque handle representing an initialized HAL tick timebase timer. */
typedef struct vso_hal_timebase_handle vso_hal_timebase_handle_t;

/** @brief Caller-owned aligned storage for one opaque timebase instance. */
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
 */
bool vso_board_get_timebase(
    vso_hal_timebase_storage_t **out_storage,
    vso_hal_timebase_config_t   *out_cfg);

/** @brief Handles the hardware timer update interrupt for @p storage. */
void vso_hal_timebase_irq_handler(vso_hal_timebase_storage_t *storage);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
