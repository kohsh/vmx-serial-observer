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

/** @brief Caller-owned concrete timebase HAL object. */
typedef struct vso_hal_timebase_obj
{
    alignas(8) uint8_t storage[VSO_HAL_TIMEBASE_STORAGE_SIZE]; /**< Backend-private state. */
} vso_hal_timebase_obj_t;

/** @brief Platform-neutral configuration for the dedicated HAL tick timer. */
typedef struct vso_hal_timebase_config
{
    vso_timer_id_t timer;   /**< Hardware timer identifier (e.g. VSO_TIMER_11). */
    uint32_t       tick_hz; /**< Tick interrupt frequency in Hz (typically 1000). */
} vso_hal_timebase_config_t;

/**
 * @brief Board-provided hook supplying caller-owned timebase object and configuration.
 */
bool vso_board_get_timebase(
    vso_hal_timebase_obj_t    **out_obj,
    vso_hal_timebase_config_t  *out_cfg);

/** @brief Handles the hardware timer update interrupt for @p obj. */
void vso_hal_timebase_irq_handler(vso_hal_timebase_obj_t *obj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
