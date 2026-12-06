/**
 * @file hal_gpio.c
 * @brief STM32F4 GPIO pin HAL adapter implementation (zero globals).
 */
#include "hal_gpio.h"
#include "hal_rcc_util.h"

static bool stm32_gpio_read(void *ctx)
{
    const vso_stm32_gpio_t *hw = (const vso_stm32_gpio_t *)ctx;
    if (hw == NULL || hw->port == NULL)
    {
        return false;
    }
    return HAL_GPIO_ReadPin(hw->port, hw->pin) == GPIO_PIN_SET;
}

static void stm32_gpio_write(void *ctx, bool high)
{
    const vso_stm32_gpio_t *hw = (const vso_stm32_gpio_t *)ctx;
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

bool vso_stm32_gpio_init(vso_stm32_gpio_t *hw, const vso_stm32_gpio_config_t *cfg)
{
    if (hw == NULL || cfg == NULL || cfg->port == NULL || cfg->pin == 0u)
    {
        return false;
    }

    hw->port = cfg->port;
    hw->pin  = cfg->pin;

    vso_stm32_enable_gpio_clk(cfg->port);

    if (cfg->mode == GPIO_MODE_OUTPUT_PP || cfg->mode == GPIO_MODE_OUTPUT_OD)
    {
        HAL_GPIO_WritePin(cfg->port, cfg->pin, cfg->initial_high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }

    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin   = cfg->pin;
    gpio.Mode  = cfg->mode;
    gpio.Pull  = cfg->pull;
    gpio.Speed = cfg->speed;
    HAL_GPIO_Init(cfg->port, &gpio);
    return true;
}

vso_hal_gpio_t vso_stm32_gpio_as_hal(vso_stm32_gpio_t *hw)
{
    vso_hal_gpio_t h = { .ops = &kStm32GpioOps, .ctx = hw };
    return h;
}
