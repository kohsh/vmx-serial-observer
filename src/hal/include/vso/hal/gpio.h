/**
 * @file gpio.h
 * @brief Portable digital GPIO HAL interface and opaque factory declaration.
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

/** @brief Opaque byte storage size for one concrete platform GPIO pin instance. */
#define VSO_HAL_GPIO_STORAGE_SIZE  (16u)

/** @brief Operations table for a single digital GPIO pin. */
typedef struct vso_hal_gpio_ops
{
    bool (*read)(void *ctx);             /**< Returns true for logic HIGH, false for LOW. */
    void (*write)(void *ctx, bool high); /**< Drives pin HIGH (true) or LOW (false). */
} vso_hal_gpio_ops_t;

/** @brief Bound digital GPIO pin interface (vtable + backend context pointer). */
typedef struct vso_hal_gpio
{
    const vso_hal_gpio_ops_t *ops; /**< Operations vtable. */
    void                     *ctx; /**< Concrete HAL instance pointer. */
} vso_hal_gpio_t;

/** @brief Caller-owned concrete GPIO HAL object (portable interface + opaque storage). */
typedef struct vso_hal_gpio_obj
{
    vso_hal_gpio_t     iface;                              /**< Bound polymorphic interface. */
    alignas(8) uint8_t storage[VSO_HAL_GPIO_STORAGE_SIZE]; /**< Backend-private state. */
} vso_hal_gpio_obj_t;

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

/** @brief Factory initializing @p obj in-place via the active `VSO_HAL_BACKEND`. */
bool vso_hal_gpio_create(
    vso_hal_gpio_obj_t          *obj,
    const vso_hal_gpio_config_t *cfg);

/** @brief Reads the current logic level of a bound GPIO pin (false if unbound). */
static inline bool vso_hal_gpio_read(const vso_hal_gpio_t *gpio)
{
    if (gpio != NULL && gpio->ops != NULL && gpio->ops->read != NULL)
    {
        return gpio->ops->read(gpio->ctx);
    }
    return false;
}

/** @brief Writes a logic level to a bound GPIO pin (no-op if unbound). */
static inline void vso_hal_gpio_write(const vso_hal_gpio_t *gpio, bool high)
{
    if (gpio != NULL && gpio->ops != NULL && gpio->ops->write != NULL)
    {
        gpio->ops->write(gpio->ctx, high);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
