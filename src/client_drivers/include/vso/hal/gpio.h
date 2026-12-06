/**
 * @file gpio.h
 * @brief Portable digital GPIO abstraction interface passed by reference to drivers.
 *
 * @defgroup vso_hal_if Portable Hardware & OS Abstraction Interfaces
 * @brief Pure C11 hardware and RTOS vtable interfaces decoupling peripheral drivers
 *        from MCU-specific HALs (e.g. STM32CubeF4) and enabling host unit testing.
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Operations table for a single digital GPIO pin. */
typedef struct vso_hal_gpio_ops
{
    bool (*read)(void *ctx);             /**< Returns true for logic HIGH, false for LOW. */
    void (*write)(void *ctx, bool high); /**< Drives pin HIGH (true) or LOW (false). */
} vso_hal_gpio_ops_t;

/** @brief Bound digital GPIO pin handle (vtable + hardware instance pointer). */
typedef struct vso_hal_gpio
{
    const vso_hal_gpio_ops_t *ops; /**< Operations vtable (must be non-NULL for active pins). */
    void                     *ctx; /**< Concrete HAL pin object passed by pointer. */
} vso_hal_gpio_t;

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

/** @} */ /* end of vso_hal_if */
