/**
 * @file quad_timer.h
 * @brief Portable 16-bit hardware quadrature encoder timer HAL interface and factory.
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
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Opaque byte storage size for one concrete platform quadrature timer instance. */
#define VSO_HAL_QUAD_TIMER_STORAGE_SIZE  (96u)

/** @brief Opaque handle representing an initialized hardware quadrature timer. */
typedef struct vso_hal_quad_timer_handle vso_hal_quad_timer_handle_t;

/** @brief Caller-owned aligned storage for one opaque quadrature timer instance. */
typedef struct vso_hal_quad_timer_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_QUAD_TIMER_STORAGE_SIZE];
} vso_hal_quad_timer_storage_t;

/** @brief Platform-neutral configuration for a hardware quadrature encoder timer. */
typedef struct vso_hal_quad_timer_config
{
    vso_timer_id_t    timer;
    uint32_t          ic_filter; /**< Input capture glitch filter [0..15]. */
    vso_gpio_af_pin_t pin_a;
    vso_gpio_af_pin_t pin_b;
} vso_hal_quad_timer_config_t;

/** @brief Operations table for a 16-bit quadrature encoder timer peripheral. */
typedef struct vso_hal_quad_timer_ops
{
    bool     (*start)(void *ctx);                     /**< Starts quadrature counting. */
    uint16_t (*get_count)(void *ctx);                 /**< Reads current 16-bit hardware counter. */
    void     (*set_count)(void *ctx, uint16_t count); /**< Writes 16-bit hardware counter. */
} vso_hal_quad_timer_ops_t;

/** @brief Bound quadrature timer interface handle (vtable + backend instance pointer). */
typedef struct vso_hal_quad_timer
{
    const vso_hal_quad_timer_ops_t *ops; /**< Operations vtable. */
    void                           *ctx; /**< Concrete HAL timer handle passed by pointer. */
} vso_hal_quad_timer_t;

/** @brief Factory initializing a quadrature timer inside @p storage via `VSO_HAL_BACKEND`. */
vso_hal_quad_timer_handle_t *vso_hal_quad_timer_create(
    vso_hal_quad_timer_storage_t      *storage,
    const vso_hal_quad_timer_config_t *cfg);

/** @brief Wraps an opaque quadrature timer handle into `vso_hal_quad_timer_t`. */
vso_hal_quad_timer_t vso_hal_quad_timer_as_interface(vso_hal_quad_timer_handle_t *handle);

/** @brief Starts quadrature counting on a bound timer. */
static inline bool vso_hal_quad_timer_start(const vso_hal_quad_timer_t *timer)
{
    if (timer != NULL && timer->ops != NULL && timer->ops->start != NULL)
    {
        return timer->ops->start(timer->ctx);
    }
    return false;
}

/** @brief Reads the current 16-bit counter from a bound quadrature timer. */
static inline uint16_t vso_hal_quad_timer_get_count(const vso_hal_quad_timer_t *timer)
{
    if (timer != NULL && timer->ops != NULL && timer->ops->get_count != NULL)
    {
        return timer->ops->get_count(timer->ctx);
    }
    return 0u;
}

/** @brief Sets the 16-bit counter on a bound quadrature timer. */
static inline void vso_hal_quad_timer_set_count(const vso_hal_quad_timer_t *timer, uint16_t count)
{
    if (timer != NULL && timer->ops != NULL && timer->ops->set_count != NULL)
    {
        timer->ops->set_count(timer->ctx, count);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
