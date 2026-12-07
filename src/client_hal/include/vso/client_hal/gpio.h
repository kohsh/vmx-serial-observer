/**
 * @file gpio.h
 * @brief Portable digital GPIO HAL interface and opaque factory declaration.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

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

/** @brief Portable GPIO port identifiers. */
typedef enum vso_gpio_port
{
    VSO_GPIO_PORT_A = 0u,
    VSO_GPIO_PORT_B,
    VSO_GPIO_PORT_C,
    VSO_GPIO_PORT_D,
    VSO_GPIO_PORT_E,
    VSO_GPIO_PORT_H
} vso_gpio_port_t;

/** @brief Portable GPIO direction / output driver modes. */
typedef enum vso_gpio_mode
{
    VSO_GPIO_MODE_INPUT = 0u,
    VSO_GPIO_MODE_OUTPUT_PP,
    VSO_GPIO_MODE_OUTPUT_OD
} vso_gpio_mode_t;

/** @brief Portable GPIO internal pull resistor modes. */
typedef enum vso_gpio_pull
{
    VSO_GPIO_PULL_NONE = 0u,
    VSO_GPIO_PULL_UP,
    VSO_GPIO_PULL_DOWN
} vso_gpio_pull_t;

/** @brief Portable GPIO slew-rate / output drive speed levels. */
typedef enum vso_gpio_speed
{
    VSO_GPIO_SPEED_LOW = 0u,
    VSO_GPIO_SPEED_MEDIUM,
    VSO_GPIO_SPEED_HIGH,
    VSO_GPIO_SPEED_VERY_HIGH
} vso_gpio_speed_t;

/** @brief Portable alternate-function pin descriptor (pin index `0..15`, AF index `0..15`). */
typedef struct vso_gpio_af_pin
{
    vso_gpio_port_t  port;
    uint8_t          pin;
    vso_gpio_pull_t  pull;
    vso_gpio_speed_t speed;
    uint8_t          alternate;
} vso_gpio_af_pin_t;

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

/** @brief Configures a pin in push-pull alternate-function mode via `VSO_HAL_BACKEND`. */
bool vso_hal_gpio_configure_af(const vso_gpio_af_pin_t *af);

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

/** @} */ /* end of vso_client_hal */
