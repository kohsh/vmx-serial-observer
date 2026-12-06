/**
 * @file hal_gpio.h
 * @brief Opaque-handle STM32 GPIO HAL interface (zero STM32 headers or defines exposed).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_types.h"

#include <vso/hal/gpio.h>

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

/** @brief Opaque byte storage size for one STM32 GPIO pin instance. */
#define VSO_HAL_GPIO_STORAGE_SIZE  (16u)

/** @brief Opaque handle representing an initialized hardware GPIO pin. */
typedef struct vso_hal_gpio_handle vso_hal_gpio_handle_t;

/** @brief Caller-owned aligned storage for one opaque GPIO instance. */
typedef struct vso_hal_gpio_storage
{
    alignas(8) uint8_t opaque[VSO_HAL_GPIO_STORAGE_SIZE];
} vso_hal_gpio_storage_t;

/** @brief Platform-neutral configuration for a digital GPIO pin. */
typedef struct vso_hal_gpio_config
{
    vso_gpio_port_t  port;
    uint8_t          pin;          /**< Pin number `0..15`. */
    vso_gpio_mode_t  mode;
    vso_gpio_pull_t  pull;
    vso_gpio_speed_t speed;
    bool             initial_high; /**< Applied before enabling output mode. */
} vso_hal_gpio_config_t;

/** @brief Initializes a GPIO pin inside @p storage and returns its opaque handle (NULL on error). */
vso_hal_gpio_handle_t *vso_hal_gpio_init(
    vso_hal_gpio_storage_t      *storage,
    const vso_hal_gpio_config_t *cfg);

/** @brief Wraps an opaque GPIO handle into the portable `vso_hal_gpio_t` interface. */
vso_hal_gpio_t vso_hal_gpio_as_interface(vso_hal_gpio_handle_t *handle);

/** @} */ /* end of vso_stm32_hal */
