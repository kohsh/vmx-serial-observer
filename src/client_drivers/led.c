/**
 * @file led.c
 * @brief Portable digital status LED driver implementation (zero global state).
 */
#include <vso/drivers/led.h>

#include <string.h>

bool vso_led_init(vso_led_dev_t *dev, const vso_led_config_t *cfg)
{
    if (dev == NULL || cfg == NULL)
    {
        return false;
    }

    memset(dev, 0, sizeof(*dev));

    if (cfg->gpio.ops != NULL)
    {
        dev->gpio.iface = cfg->gpio;
    }
    else if (cfg->gpio_cfg != NULL)
    {
        if (!vso_hal_gpio_create(&dev->gpio, cfg->gpio_cfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    dev->active_low  = cfg->active_low;
    dev->initialized = true;
    vso_led_set(dev, cfg->initial_on);
    return true;
}

void vso_led_set(vso_led_dev_t *dev, bool on)
{
    if (dev == NULL || !dev->initialized)
    {
        return;
    }

    dev->on       = on;
    bool pin_high = dev->active_low ? (!on) : on;
    vso_hal_gpio_write(&dev->gpio.iface, pin_high);
}

bool vso_led_get(const vso_led_dev_t *dev)
{
    return (dev != NULL) && dev->on;
}
