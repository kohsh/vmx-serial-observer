/**
 * @file quad_timer.h
 * @brief Portable 16-bit hardware quadrature encoder timer HAL interface and factory.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>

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

/** @brief Operations table for a 16-bit quadrature encoder timer peripheral. */
typedef struct vso_hal_quad_timer_ops
{
    bool     (*start)(void *ctx);                     /**< Starts quadrature counting. */
    uint16_t (*get_count)(void *ctx);                 /**< Reads current 16-bit hardware counter. */
    void     (*set_count)(void *ctx, uint16_t count); /**< Writes 16-bit hardware counter. */
} vso_hal_quad_timer_ops_t;

/** @brief Bound quadrature timer interface (vtable + backend context pointer). */
typedef struct vso_hal_quad_timer
{
    const vso_hal_quad_timer_ops_t *ops; /**< Operations vtable. */
    void                           *ctx; /**< Concrete HAL instance pointer. */
} vso_hal_quad_timer_t;

/** @brief Caller-owned concrete quadrature timer HAL object (interface + opaque storage). */
typedef struct vso_hal_quad_timer_obj
{
    vso_hal_quad_timer_t iface;                                    /**< Bound polymorphic interface. */
    alignas(8) uint8_t   storage[VSO_HAL_QUAD_TIMER_STORAGE_SIZE]; /**< Backend-private state. */
} vso_hal_quad_timer_obj_t;

/** @brief Platform-neutral configuration for a hardware quadrature encoder timer. */
typedef struct vso_hal_quad_timer_config
{
    uint8_t           timer_id;  /**< Hardware timer instance number (e.g. `3`, `4`). */
    uint32_t          ic_filter; /**< Input capture glitch filter [0..15]. */
    vso_gpio_af_pin_t pin_a;
    vso_gpio_af_pin_t pin_b;
} vso_hal_quad_timer_config_t;

/** @brief Factory initializing @p obj in-place via the active `VSO_HAL_BACKEND`. */
bool vso_hal_quad_timer_create(
    vso_hal_quad_timer_obj_t          *obj,
    const vso_hal_quad_timer_config_t *cfg);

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

/** @} */ /* end of vso_client_hal */
