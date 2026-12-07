/**
 * @file led.h
 * @brief Portable digital status LED driver owning its GPIO HAL resource.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Configuration passed to `vso_led_init()`. */
typedef struct vso_led_config
{
    const vso_hal_gpio_config_t *gpio_cfg;   /**< Hardware GPIO config (used when `gpio.ops == NULL`). */
    vso_hal_gpio_t               gpio;       /**< Optional pre-bound GPIO interface (for host mocks). */
    bool                         active_low; /**< True if logic LOW illuminates the LED. */
    bool                         initial_on; /**< Initial logical LED state. */
} vso_led_config_t;

/** @brief Per-instance status LED device owning its GPIO HAL object. */
typedef struct vso_led_dev
{
    vso_hal_gpio_obj_t gpio;        /**< Owned GPIO HAL object. */
    bool               active_low;  /**< Polarity inversion flag. */
    bool               on;          /**< Current logical LED state. */
    bool               initialized; /**< True once `vso_led_init()` succeeds. */
} vso_led_dev_t;

/** @brief Initializes an LED device, creating its owned GPIO HAL resource if configured. */
bool vso_led_init(vso_led_dev_t *dev, const vso_led_config_t *cfg);

/** @brief Drives the LED logically on or off (respecting `active_low`). */
void vso_led_set(vso_led_dev_t *dev, bool on);

/** @brief Returns the last applied logical LED state. */
bool vso_led_get(const vso_led_dev_t *dev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
