/**
 * @file stm32_gpio.c
 * @brief STM32F4 GPIO pin HAL adapter implementation (opaque handle, zero globals).
 */
#include <vso/hal/gpio.h>
#include "stm32_map.h"

#include <stddef.h>

typedef struct stm32_gpio
{
    GPIO_TypeDef *port;
    uint16_t      pin;
} stm32_gpio_t;

_Static_assert(sizeof(stm32_gpio_t) <= VSO_HAL_GPIO_STORAGE_SIZE,
               "VSO_HAL_GPIO_STORAGE_SIZE is too small");
_Static_assert(_Alignof(stm32_gpio_t) <= 8u,
               "stm32_gpio_t alignment exceeds storage alignment");
_Static_assert((offsetof(vso_hal_gpio_obj_t, storage) % 8u) == 0u,
               "vso_hal_gpio_obj_t.storage must be 8-byte aligned");

static bool stm32_gpio_read(void *ctx)
{
    const stm32_gpio_t *hw = (const stm32_gpio_t *)ctx;
    if (hw == NULL || hw->port == NULL)
    {
        return false;
    }
    return HAL_GPIO_ReadPin(hw->port, hw->pin) == GPIO_PIN_SET;
}

static void stm32_gpio_write(void *ctx, bool high)
{
    const stm32_gpio_t *hw = (const stm32_gpio_t *)ctx;
    if (hw == NULL || hw->port == NULL)
    {
        return;
    }
    HAL_GPIO_WritePin(hw->port, hw->pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static const vso_hal_gpio_ops_t kStm32GpioOps = {
    .read  = stm32_gpio_read,
    .write = stm32_gpio_write
};

bool vso_hal_gpio_create(
    vso_hal_gpio_obj_t          *obj,
    const vso_hal_gpio_config_t *cfg)
{
    if (obj == NULL || cfg == NULL)
    {
        return false;
    }

    GPIO_TypeDef *port = vso_map_gpio_port(cfg->port);
    uint16_t      pin  = vso_map_gpio_pin(cfg->pin);
    if (port == NULL || pin == 0u)
    {
        return false;
    }

    stm32_gpio_t *hw = (stm32_gpio_t *)(void *)obj->storage;
    hw->port = port;
    hw->pin  = pin;

    vso_enable_gpio_clk(cfg->port);

    if (cfg->mode == VSO_GPIO_MODE_OUTPUT_PP || cfg->mode == VSO_GPIO_MODE_OUTPUT_OD)
    {
        HAL_GPIO_WritePin(port, pin, cfg->initial_high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }

    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin   = pin;
    gpio.Mode  = vso_map_gpio_mode(cfg->mode);
    gpio.Pull  = vso_map_gpio_pull(cfg->pull);
    gpio.Speed = vso_map_gpio_speed(cfg->speed);
    HAL_GPIO_Init(port, &gpio);

    obj->iface.ops = &kStm32GpioOps;
    obj->iface.ctx = hw;
    return true;
}
