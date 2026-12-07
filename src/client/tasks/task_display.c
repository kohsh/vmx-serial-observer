/**
 * @file task_display.c
 * @ingroup vso_client_firmware
 * @brief `DisplayTask` implementation (zero globals, zero MCU/RTOS vendor headers).
 */
#include "task_display.h"
#include "system_context.h"

#include <stdbool.h>
#include <stdint.h>

static void lcd_flush_adapter(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pixels,
    void           *user_data)
{
    vso_st7789_dev_t *lcd = (vso_st7789_dev_t *)user_data;
    /* Strip buffers are exclusively owned by DisplayTask; in-place byte-swap is safe. */
    vso_st7789_flush_rect(lcd, x0, y0, x1, y1, (uint16_t *)(uintptr_t)pixels);
}

void vso_task_display(void *pvParameters)
{
    vso_system_t *sys = (vso_system_t *)pvParameters;

    /* Initialize PWM backlight and ST7789VW once OS scheduler & timers are live. */
    (void)vso_system_init_display(sys);

    const vso_ui_target_t uiTarget = {
        .strip_buf_a = sys->core.strip_buf_a,
        .strip_buf_b = sys->core.strip_buf_b,
        .flush_fn    = lcd_flush_adapter,
        .user_data   = &sys->devices.display.dev
    };

    uint32_t lastTickMs   = vso_os_now_ms(&sys->os.api);
    uint32_t lastDiagMs   = lastTickMs;
    uint32_t lastRenderMs = lastTickMs;

    vso_system_mark_dirty_strips(sys, VSO_UI_ALL_STRIPS_MASK);

    for (;;)
    {
        (void)vso_os_task_notify_take(&sys->os.api, VSO_DISPLAY_FRAME_PERIOD_MS);

        uint32_t now = vso_os_now_ms(&sys->os.api);
        uint32_t dt  = now - lastTickMs;
        lastTickMs   = now;

        bool     urgent_input = false;
        uint16_t dirty        = vso_system_take_dirty_strips(sys);

        /* Drain all pending encoder/button events and apply under state mutex. */
        vso_input_event_t ev;
        while (vso_os_queue_receive(&sys->os.api, sys->os.input_queue, &ev, 0u))
        {
            vso_client_app_actions_t act = { 0 };
            if (vso_os_mutex_lock(&sys->os.api, sys->os.state_mutex, VSO_OS_WAIT_FOREVER))
            {
                act = vso_client_app_handle_input(&sys->core.app, &sys->core.proto, &ev, now);
                vso_os_mutex_unlock(&sys->os.api, sys->os.state_mutex);
            }
            if (act.backlight_changed)
            {
                vso_backlight_set(&sys->devices.backlight.dev, act.effective_backlight_pct);
            }
            if (act.full_redraw || act.ui_dirty)
            {
                dirty        = VSO_UI_ALL_STRIPS_MASK;
                urgent_input = true;
            }
        }

        /* Rate-limit peak-only redraws to ~20 FPS while keeping user inputs instantaneous. */
        if (!urgent_input && dirty != 0u && dirty != VSO_UI_ALL_STRIPS_MASK && (now - lastRenderMs) < 50u)
        {
            vso_system_restore_dirty_strips(sys, dirty);
            continue;
        }

        /* Advance peak-hold ballistics and refresh Diagnostics page periodically. */
        if (vso_os_mutex_lock(&sys->os.api, sys->os.state_mutex, VSO_OS_WAIT_FOREVER))
        {
            vso_client_app_sync_scroll(&sys->core.app, &sys->core.audio_state);
            if (vso_client_state_tick_peaks(&sys->core.audio_state, dt))
            {
                dirty |= vso_ui_peak_dirty_mask(sys->core.app.mode);
            }
            if (sys->core.app.mode == VSO_APP_MODE_DIAGNOSTICS && (now - lastDiagMs) >= 250u)
            {
                lastDiagMs = now;
                dirty      = VSO_UI_ALL_STRIPS_MASK;
            }

            if (dirty != 0u)
            {
                sys->core.render_state = sys->core.audio_state;
                vso_client_proto_get_diag(&sys->core.proto, &sys->core.render_diag);
            }
            vso_os_mutex_unlock(&sys->os.api, sys->os.state_mutex);
        }

        if (dirty != 0u)
        {
            /* Populate live OS telemetry via portable OS interface before rendering. */
            vso_os_heap_stats_t heap = { 0 };
            vso_os_get_heap_stats(&sys->os.api, &heap);

            sys->core.render_diag.rtos_free_heap_bytes   = heap.free_bytes;
            sys->core.render_diag.rtos_min_heap_bytes    = heap.min_ever_free_bytes;
            sys->core.render_diag.rtos_proto_stack_hwm   = (sys->os.protocol_task != NULL)
                                                               ? vso_os_get_task_stack_hwm(&sys->os.api, sys->os.protocol_task)
                                                               : 0u;
            sys->core.render_diag.rtos_input_stack_hwm   = (sys->os.input_task != NULL)
                                                               ? vso_os_get_task_stack_hwm(&sys->os.api, sys->os.input_task)
                                                               : 0u;
            sys->core.render_diag.rtos_display_stack_hwm = vso_os_get_task_stack_hwm(&sys->os.api, NULL);
            sys->core.render_diag.board_name             = (sys->board != NULL) ? sys->board->name : NULL;

            (void)vso_ui_render(
                &uiTarget, &sys->core.app, &sys->core.render_state, &sys->core.render_diag, dirty);
            vso_st7789_wait_idle(&sys->devices.display.dev);
            lastRenderMs = now;
        }
    }
}
