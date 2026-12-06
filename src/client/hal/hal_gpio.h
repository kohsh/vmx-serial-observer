/**
 * @file hal_gpio.h
 * @brief STM32F4 GPIO pin HAL adapter implementing `vso_hal_gpio_t` (zero globals).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include <vso/hal/gpio.h>

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Configuration for initializing a single STM32 digital GPIO pin. */
typedef struct vso_stm32_gpio_config
{
    GPIO_TypeDef *port;         /**< GPIO port base (e.g. GPIOA, GPIOB, GPIOC). */
    uint16_t      pin;          /**< Single GPIO pin bitmask (e.g. GPIO_PIN_2). */
    uint32_t      mode;         /**< GPIO mode (e.g. GPIO_MODE_OUTPUT_PP, GPIO_MODE_INPUT). */
    uint32_t      pull;         /**< Pull resistor config (GPIO_NOPULL / GPIO_PULLUP / GPIO_PULLDOWN). */
    uint32_t      speed;        /**< GPIO output speed (e.g. GPIO_SPEED_FREQ_HIGH). */
    bool          initial_high; /**< Initial output logic state (applied when mode is output). */
} vso_stm32_gpio_config_t;

/** @brief Concrete STM32 GPIO pin instance (lives inside the global object tree). */
typedef struct vso_stm32_gpio
{
    GPIO_TypeDef *port;
    uint16_t      pin;
} vso_stm32_gpio_t;

/** @brief Enables GPIO port clock, configures the pin, and initializes @p hw. */
bool vso_stm32_gpio_init(vso_stm32_gpio_t *hw, const vso_stm32_gpio_config_t *cfg);

/** @brief Returns a portable `vso_hal_gpio_t` interface bound to @p hw. */
vso_hal_gpio_t vso_stm32_gpio_as_hal(vso_stm32_gpio_t *hw);

/** @} */ /* end of vso_stm32_hal */
