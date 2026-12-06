/**
 * @file backlight.h
 * @brief Portable PWM backlight driver decoupled from hardware timers via @ref vso_hal_if.
 *
 * @defgroup vso_client_drivers Portable Client Peripheral Drivers
 * @brief Standalone, host-testable C11 device drivers with zero global state. Every
 *        driver operates strictly on an instance object (`vso_*_dev_t`) passed by pointer
 *        and interacts with hardware/RTOS services exclusively through @ref vso_hal_if.
 * @{
 */
#pragma once

#include <vso/hal/pwm.h>

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Static configuration passed to `vso_backlight_init()`. */
typedef struct vso_backlight_config
{
    vso_hal_pwm_t pwm;           /**< Bound PWM output channel handle. */
    uint32_t      max_compare;   /**< Timer compare value corresponding to 100% brightness. */
    uint8_t       initial_pct;   /**< Initial brightness percentage [0..100]. */
    bool          active_low;    /**< True if 0 compare = full brightness (inverted PWM). */
} vso_backlight_config_t;

/** @brief Per-instance backlight device object (lives in the global system object tree). */
typedef struct vso_backlight_dev
{
    vso_hal_pwm_t pwm;           /**< Bound PWM output channel handle. */
    uint32_t      max_compare;   /**< Compare value at 100% duty. */
    uint8_t       current_pct;   /**< Last applied brightness percentage [0..100]. */
    bool          active_low;    /**< Polarity inversion flag. */
    bool          initialized;   /**< True once `vso_backlight_init()` succeeds. */
} vso_backlight_dev_t;

/**
 * @brief Initializes a backlight device instance, sets initial duty, and starts PWM.
 * @param dev Backlight device instance pointer.
 * @param cfg Configuration binding PWM HAL handle, scale, polarity, and initial brightness.
 * @return true on success.
 */
bool vso_backlight_init(vso_backlight_dev_t *dev, const vso_backlight_config_t *cfg);

/**
 * @brief Sets LCD backlight brightness percentage [0..100] (values > 100 clamp to 100).
 * @param dev     Backlight device instance pointer.
 * @param percent Desired brightness percentage.
 */
void vso_backlight_set(vso_backlight_dev_t *dev, uint8_t percent);

/**
 * @brief Returns the last applied brightness percentage [0..100].
 * @param dev Backlight device instance pointer.
 * @return Current brightness percentage, or 0 if @p dev is NULL.
 */
uint8_t vso_backlight_get(const vso_backlight_dev_t *dev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
