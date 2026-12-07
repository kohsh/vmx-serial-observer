/**
 * @file backlight.c
 * @brief Portable PWM backlight driver implementation (zero global state).
 */
#include <vso/drivers/backlight.h>

#include <string.h>

static uint32_t pct_to_compare(const vso_backlight_dev_t *dev, uint8_t pct)
{
    uint32_t clamped = (pct > 100u) ? 100u : (uint32_t)pct;
    uint32_t duty    = (clamped * dev->max_compare) / 100u;
    return dev->active_low ? (dev->max_compare - duty) : duty;
}

bool vso_backlight_init(vso_backlight_dev_t *dev, const vso_backlight_config_t *cfg)
{
    if (dev == NULL || cfg == NULL || cfg->max_compare == 0u)
    {
        return false;
    }

    memset(dev, 0, sizeof(*dev));

    if (cfg->pwm.ops != NULL)
    {
        dev->pwm.iface = cfg->pwm;
    }
    else if (cfg->pwm_cfg != NULL)
    {
        if (!vso_hal_pwm_create(&dev->pwm, cfg->pwm_cfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    dev->max_compare = cfg->max_compare;
    dev->active_low  = cfg->active_low;

    uint8_t clamped = (cfg->initial_pct > 100u) ? 100u : cfg->initial_pct;
    dev->current_pct = clamped;
    vso_hal_pwm_set_compare(&dev->pwm.iface, pct_to_compare(dev, clamped));

    if (!vso_hal_pwm_start(&dev->pwm.iface))
    {
        return false;
    }

    dev->initialized = true;
    return true;
}

void vso_backlight_set(vso_backlight_dev_t *dev, uint8_t percent)
{
    if (dev == NULL || !dev->initialized)
    {
        return;
    }

    uint8_t clamped = (percent > 100u) ? 100u : percent;
    dev->current_pct = clamped;
    vso_hal_pwm_set_compare(&dev->pwm.iface, pct_to_compare(dev, clamped));
}

uint8_t vso_backlight_get(const vso_backlight_dev_t *dev)
{
    return (dev != NULL) ? dev->current_pct : 0u;
}
