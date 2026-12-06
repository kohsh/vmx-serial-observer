/**
 * @file hal_quad_timer.h
 * @brief Opaque-handle STM32 quadrature timer HAL interface (zero STM32 headers exposed).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_types.h"

#include <vso/hal/quad_timer.h>

#include <stdalign.h>
#include <stdint.h>

/** @brief Opaque byte storage size for one STM32 quadrature timer instance. */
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

/** @brief Initializes a quadrature timer inside @p storage and returns its opaque handle. */
vso_hal_quad_timer_handle_t *vso_hal_quad_timer_init(
    vso_hal_quad_timer_storage_t      *storage,
    const vso_hal_quad_timer_config_t *cfg);

/** @brief Wraps an opaque quadrature timer handle into `vso_hal_quad_timer_t`. */
vso_hal_quad_timer_t vso_hal_quad_timer_as_interface(vso_hal_quad_timer_handle_t *handle);

/** @} */ /* end of vso_stm32_hal */
