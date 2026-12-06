/**
 * @file hal_gpio.c
 * @brief STM32F4 GPIO pin HAL adapter implementation (opaque handle, zero globals).
 */
#include "hal_gpio.h"
#include "internal/stm32_map.h"

#include <stddef.h>

struct vso_hal_gpio_handle
{
    GPIO_TypeDef *port;
    uint16_t      pin;
};

_Static_assert(sizeof(struct vso_hal_gpio_handle) <= sizeof(vso_hal_gpio_storage_t),
               "VSO_HAL_GPIO_STORAGE_SIZE is too small");
_Static_assert(_Alignof(struct vso_hal_gpio_handle) <= _Alignof(vso_hal_gpio_storage_t),
               "vso_hal_gpio_storage_t alignment is insufficient");

static bool stm32_gpio_read(void *ctx)
{
    const struct vso_hal_gpio_handle *hw = (const struct vso_hal_gpio_handle *)ctx;
    if (hw == NULL || hw->port == NULL)
    {
        return false;
    }
    return HAL_GPIO_ReadPin(hw->port, hw->pin) == GPIO_PIN_SET;
}

static void stm32_gpio_write(void *ctx, bool high)
{
    const struct vso_hal_gpio_handle *hw = (const struct vso_hal_gpio_handle *)ctx;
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

vso_hal_gpio_handle_t *vso_hal_gpio_init(
    vso_hal_gpio_storage_t      *storage,
    const vso_hal_gpio_config_t *cfg)
{
    if (storage == NULL || cfg == NULL)
    {
        return NULL;
    }

    GPIO_TypeDef *port = vso_map_gpio_port(cfg->port);
    uint16_t      pin  = vso_map_gpio_pin(cfg->pin);
    if (port == NULL || pin == 0u)
    {
        return NULL;
    }

    struct vso_hal_gpio_handle *hw = (struct vso_hal_gpio_handle *)(void *)storage;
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
    return hw;
}

vso_hal_gpio_t vso_hal_gpio_as_interface(vso_hal_gpio_handle_t *handle)
{
    vso_hal_gpio_t h = { .ops = &kStm32GpioOps, .ctx = handle };
    return h;
}
