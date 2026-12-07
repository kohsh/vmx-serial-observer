/**
 * @file encoder.h
 * @brief Portable single-axis rotary encoder + debounced pushbutton driver.
 *
 * Each `vso_encoder_dev_t` instance represents one rotary encoder switch (quadrature
 * timer + pushbutton GPIO + semantic event mappings). Boards instantiate as many
 * `vso_encoder_dev_t` objects as needed inside their global system object tree.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

#include <vso/client_hal/gpio.h>
#include <vso/client_hal/quad_timer.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Default quadrature counts per mechanical detent (4 for full-cycle EC11 encoders). */
#define VSO_ENC_DEFAULT_COUNTS_PER_DETENT   (4)

/** @brief Default pushbutton debounce duration and long-press threshold in milliseconds. */
#define VSO_BTN_DEFAULT_DEBOUNCE_MS         (20u)
#define VSO_BTN_DEFAULT_LONG_PRESS_MS       (700u)

/** @brief Hardware-level events emitted by a rotary encoder switch. */
typedef enum vso_encoder_event_kind
{
    VSO_ENCODER_EVENT_NONE = 0,    /**< No event. */
    VSO_ENCODER_EVENT_ROTATE,      /**< Detent rotation (signed step count in `delta`). */
    VSO_ENCODER_EVENT_SHORT_PRESS, /**< Debounced short pushbutton press/release. */
    VSO_ENCODER_EVENT_LONG_PRESS   /**< Debounced pushbutton held past `long_press_ms`. */
} vso_encoder_event_kind_t;

/** @brief Single event produced by `vso_encoder_poll()`. */
typedef struct vso_encoder_event
{
    vso_encoder_event_kind_t kind;  /**< Event kind. */
    int16_t                  delta; /**< Signed detent delta for `VSO_ENCODER_EVENT_ROTATE`. */
} vso_encoder_event_t;

/** @brief Configuration for a single rotary encoder + pushbutton instance. */
typedef struct vso_encoder_config
{
    const vso_hal_quad_timer_config_t *timer_cfg;         /**< Hardware timer config (used when `timer.ops == NULL`). */
    const vso_hal_gpio_config_t       *button_cfg;        /**< Optional hardware button GPIO config. */
    vso_hal_quad_timer_t               timer;             /**< Optional pre-bound timer interface (for host mocks). */
    vso_hal_gpio_t                     button;            /**< Optional pre-bound button interface (for host mocks). */
    int32_t                            counts_per_detent; /**< Quadrature counts per detent (0 -> default 4). */
    uint32_t                           debounce_ms;       /**< Debounce interval in ms (0 -> default 20). */
    uint32_t                           long_press_ms;     /**< Long-press hold threshold in ms (0 -> default 700). */
    bool                               button_active_low; /**< True for pull-up active-low switches. */
    bool                               enable_long_press; /**< True to emit `VSO_ENCODER_EVENT_LONG_PRESS`. */
} vso_encoder_config_t;

/** @brief Per-instance rotary encoder + debounced button device owning its HAL objects. */
typedef struct vso_encoder_dev
{
    vso_hal_quad_timer_obj_t timer;             /**< Owned 16-bit quadrature timer HAL object. */
    vso_hal_gpio_obj_t       button;            /**< Owned pushbutton GPIO HAL object. */
    int32_t                  counts_per_detent;
    uint32_t                 debounce_ms;
    uint32_t                 long_press_ms;
    bool                     button_active_low;
    bool                     enable_long_press;

    uint16_t                 last_cnt;
    int32_t                  accum;

    bool                     raw_prev;
    bool                     stable_pressed;
    bool                     long_fired;
    uint32_t                 debounce_elapsed_ms;
    uint32_t                 hold_ms;
    bool                     initialized;
} vso_encoder_dev_t;

/**
 * @brief Initializes an encoder device, zeros its quadrature counter, and starts counting.
 * @param dev Encoder device instance pointer.
 * @param cfg Encoder HAL bindings and behavior configuration.
 * @return true on success.
 */
bool vso_encoder_init(vso_encoder_dev_t *dev, const vso_encoder_config_t *cfg);

/**
 * @brief Polls one encoder's quadrature axis and pushbutton, appending hardware events.
 *
 * @param dev        Encoder device instance pointer.
 * @param dt_ms      Elapsed milliseconds since previous poll.
 * @param out_events Destination event array.
 * @param max_events Capacity of @p out_events.
 * @return Number of events written to @p out_events.
 */
size_t vso_encoder_poll(
    vso_encoder_dev_t   *dev,
    uint32_t             dt_ms,
    vso_encoder_event_t *out_events,
    size_t               max_events);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
