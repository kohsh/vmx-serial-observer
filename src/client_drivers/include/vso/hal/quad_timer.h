/**
 * @file quad_timer.h
 * @brief Portable 16-bit hardware quadrature encoder timer abstraction interface.
 *
 * @addtogroup vso_hal_if
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Operations table for a 16-bit quadrature encoder timer peripheral. */
typedef struct vso_hal_quad_timer_ops
{
    bool     (*start)(void *ctx);                     /**< Starts quadrature counting. */
    uint16_t (*get_count)(void *ctx);                 /**< Reads current 16-bit hardware counter. */
    void     (*set_count)(void *ctx, uint16_t count); /**< Resets/writes 16-bit hardware counter. */
} vso_hal_quad_timer_ops_t;

/** @brief Bound quadrature timer handle (vtable + concrete HAL instance pointer). */
typedef struct vso_hal_quad_timer
{
    const vso_hal_quad_timer_ops_t *ops; /**< Operations vtable. */
    void                           *ctx; /**< Concrete HAL timer object passed by pointer. */
} vso_hal_quad_timer_t;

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

/** @} */ /* end of vso_hal_if */
