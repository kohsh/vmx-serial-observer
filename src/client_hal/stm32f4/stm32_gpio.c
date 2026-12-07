/**
 * @file stm32_gpio.c
 * @brief STM32F4 GPIO pin HAL adapter implementation (opaque handle, zero globals).
 */
#include <vso/client_hal/gpio.h>

#include <stm32f4xx_hal.h>

#include <stddef.h>

static GPIO_TypeDef *map_gpio_port(vso_gpio_port_t port)
{
    switch (port)
    {
        case VSO_GPIO_PORT_A: return GPIOA;
        case VSO_GPIO_PORT_B: return GPIOB;
        case VSO_GPIO_PORT_C: return GPIOC;
        case VSO_GPIO_PORT_D: return GPIOD;
        case VSO_GPIO_PORT_E: return GPIOE;
        case VSO_GPIO_PORT_H: return GPIOH;
        default:              return NULL;
    }
}

static uint16_t map_gpio_pin(uint8_t pin)
{
    return (pin < 16u) ? (uint16_t)(1u << pin) : 0u;
}

static uint32_t map_gpio_mode(vso_gpio_mode_t mode)
{
    switch (mode)
    {
        case VSO_GPIO_MODE_INPUT:     return GPIO_MODE_INPUT;
        case VSO_GPIO_MODE_OUTPUT_PP: return GPIO_MODE_OUTPUT_PP;
        case VSO_GPIO_MODE_OUTPUT_OD: return GPIO_MODE_OUTPUT_OD;
        default:                      return GPIO_MODE_INPUT;
    }
}

static uint32_t map_gpio_pull(vso_gpio_pull_t pull)
{
    switch (pull)
    {
        case VSO_GPIO_PULL_NONE: return GPIO_NOPULL;
        case VSO_GPIO_PULL_UP:   return GPIO_PULLUP;
        case VSO_GPIO_PULL_DOWN: return GPIO_PULLDOWN;
        default:                 return GPIO_NOPULL;
    }
}

static uint32_t map_gpio_speed(vso_gpio_speed_t speed)
{
    switch (speed)
    {
        case VSO_GPIO_SPEED_LOW:       return GPIO_SPEED_FREQ_LOW;
        case VSO_GPIO_SPEED_MEDIUM:    return GPIO_SPEED_FREQ_MEDIUM;
        case VSO_GPIO_SPEED_HIGH:      return GPIO_SPEED_FREQ_HIGH;
        case VSO_GPIO_SPEED_VERY_HIGH: return GPIO_SPEED_FREQ_VERY_HIGH;
        default:                       return GPIO_SPEED_FREQ_LOW;
    }
}

static void enable_gpio_clk(vso_gpio_port_t port)
{
    switch (port)
    {
        case VSO_GPIO_PORT_A: __HAL_RCC_GPIOA_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_B: __HAL_RCC_GPIOB_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_C: __HAL_RCC_GPIOC_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_D: __HAL_RCC_GPIOD_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_E: __HAL_RCC_GPIOE_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_H: __HAL_RCC_GPIOH_CLK_ENABLE(); break;
        default: break;
    }
}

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

    GPIO_TypeDef *port = map_gpio_port(cfg->port);
    uint16_t      pin  = map_gpio_pin(cfg->pin);
    if (port == NULL || pin == 0u)
    {
        return false;
    }

    stm32_gpio_t *hw = (stm32_gpio_t *)(void *)obj->storage;
    hw->port = port;
    hw->pin  = pin;

    enable_gpio_clk(cfg->port);

    if (cfg->mode == VSO_GPIO_MODE_OUTPUT_PP || cfg->mode == VSO_GPIO_MODE_OUTPUT_OD)
    {
        HAL_GPIO_WritePin(port, pin, cfg->initial_high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }

    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin   = pin;
    gpio.Mode  = map_gpio_mode(cfg->mode);
    gpio.Pull  = map_gpio_pull(cfg->pull);
    gpio.Speed = map_gpio_speed(cfg->speed);
    HAL_GPIO_Init(port, &gpio);

    obj->iface.ops = &kStm32GpioOps;
    obj->iface.ctx = hw;
    return true;
}

bool vso_hal_gpio_configure_af(const vso_gpio_af_pin_t *af)
{
    if (af == NULL)
    {
        return false;
    }

    GPIO_TypeDef *port = map_gpio_port(af->port);
    uint16_t      pin  = map_gpio_pin(af->pin);
    if (port == NULL || pin == 0u)
    {
        return false;
    }

    enable_gpio_clk(af->port);

    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin       = pin;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = map_gpio_pull(af->pull);
    gpio.Speed     = map_gpio_speed(af->speed);
    gpio.Alternate = (uint32_t)af->alternate;
    HAL_GPIO_Init(port, &gpio);
    return true;
}
