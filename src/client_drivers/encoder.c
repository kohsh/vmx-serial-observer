/**
 * @file encoder.c
 * @brief Portable quadrature encoder + pushbutton debouncer implementation (zero globals).
 */
#include <vso/drivers/encoder.h>

#include <string.h>

static int16_t sample_detents(vso_encoder_dev_t *dev)
{
    uint16_t now   = vso_hal_quad_timer_get_count(&dev->timer);
    int16_t  delta = (int16_t)(now - dev->last_cnt);
    dev->last_cnt  = now;
    dev->accum    += (int32_t)delta;

    int16_t detents = (int16_t)(dev->accum / dev->counts_per_detent);
    dev->accum     -= (int32_t)detents * dev->counts_per_detent;
    return detents;
}

static void poll_button(
    vso_encoder_dev_t *dev,
    bool               raw_pressed,
    uint32_t           dt_ms,
    vso_input_event_t *out_events,
    size_t            *out_count,
    size_t             max_events)
{
    if (raw_pressed != dev->raw_prev)
    {
        dev->raw_prev            = raw_pressed;
        dev->debounce_elapsed_ms = 0u;
    }
    else if (dev->debounce_elapsed_ms < dev->debounce_ms)
    {
        dev->debounce_elapsed_ms += dt_ms;
    }

    if (dev->debounce_elapsed_ms >= dev->debounce_ms && raw_pressed != dev->stable_pressed)
    {
        dev->stable_pressed = raw_pressed;
        if (raw_pressed)
        {
            dev->hold_ms    = 0u;
            dev->long_fired = false;
        }
        else
        {
            /* Emit short-press on release if long-press did not already trigger. */
            if (!dev->long_fired && dev->short_press_kind != VSO_INPUT_NONE && *out_count < max_events)
            {
                out_events[*out_count].kind  = dev->short_press_kind;
                out_events[*out_count].delta = 0;
                (*out_count)++;
            }
            dev->hold_ms    = 0u;
            dev->long_fired = false;
        }
    }

    if (dev->stable_pressed && !dev->long_fired && dev->long_press_kind != VSO_INPUT_NONE)
    {
        dev->hold_ms += dt_ms;
        if (dev->hold_ms >= dev->long_press_ms)
        {
            dev->long_fired = true;
            if (*out_count < max_events)
            {
                out_events[*out_count].kind  = dev->long_press_kind;
                out_events[*out_count].delta = 0;
                (*out_count)++;
            }
        }
    }
}

bool vso_encoder_init(vso_encoder_dev_t *dev, const vso_encoder_config_t *cfg)
{
    if (dev == NULL || cfg == NULL || cfg->timer.ops == NULL)
    {
        return false;
    }

    memset(dev, 0, sizeof(*dev));
    dev->timer             = cfg->timer;
    dev->button            = cfg->button;
    dev->counts_per_detent = (cfg->counts_per_detent > 0) ? cfg->counts_per_detent : VSO_ENC_DEFAULT_COUNTS_PER_DETENT;
    dev->debounce_ms       = (cfg->debounce_ms > 0u) ? cfg->debounce_ms : VSO_BTN_DEFAULT_DEBOUNCE_MS;
    dev->long_press_ms     = (cfg->long_press_ms > 0u) ? cfg->long_press_ms : VSO_BTN_DEFAULT_LONG_PRESS_MS;
    dev->button_active_low = cfg->button_active_low;
    dev->rotate_kind       = cfg->rotate_kind;
    dev->short_press_kind  = cfg->short_press_kind;
    dev->long_press_kind   = cfg->long_press_kind;

    vso_hal_quad_timer_set_count(&dev->timer, 0u);
    if (!vso_hal_quad_timer_start(&dev->timer))
    {
        return false;
    }

    dev->last_cnt    = vso_hal_quad_timer_get_count(&dev->timer);
    dev->initialized = true;
    return true;
}

size_t vso_encoder_poll(
    vso_encoder_dev_t *dev,
    uint32_t           dt_ms,
    vso_input_event_t *out_events,
    size_t             max_events)
{
    if (dev == NULL || !dev->initialized || out_events == NULL || max_events == 0u)
    {
        return 0u;
    }

    size_t count = 0u;

    int16_t detents = sample_detents(dev);
    if (detents != 0 && dev->rotate_kind != VSO_INPUT_NONE && count < max_events)
    {
        out_events[count].kind  = dev->rotate_kind;
        out_events[count].delta = detents;
        count++;
    }

    if (dev->button.ops != NULL)
    {
        bool pin_high    = vso_hal_gpio_read(&dev->button);
        bool raw_pressed = dev->button_active_low ? (!pin_high) : pin_high;
        poll_button(dev, raw_pressed, dt_ms, out_events, &count, max_events);
    }

    return count;
}
