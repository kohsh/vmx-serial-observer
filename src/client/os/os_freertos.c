/**
 * @file os_freertos.c
 * @brief FreeRTOS implementation of `vso_hal_os_ops_t` (zero mutable globals, zero header leaks).
 *
 * This is the sole translation unit in the firmware that includes FreeRTOS headers and
 * translates opaque `vso_os_*_t *` handles into FreeRTOS kernel primitives.
 */
#include "os_freertos.h"
#include "hal_system.h"

#include <FreeRTOS.h>
#include <queue.h>
#include <semphr.h>
#include <task.h>

#include <stdio.h>

static TickType_t to_ticks(uint32_t timeout_ms)
{
    if (timeout_ms == VSO_OS_WAIT_FOREVER)
    {
        return portMAX_DELAY;
    }
    return pdMS_TO_TICKS(timeout_ms);
}

static bool os_is_scheduler_running(void *ctx)
{
    (void)ctx;
    return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

static void os_start_scheduler(void *ctx)
{
    (void)ctx;
    vTaskStartScheduler();
}

static uint32_t os_now_ms(void *ctx)
{
    (void)ctx;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    }
    return vso_hal_system_get_tick_ms();
}

static void os_delay_ms(void *ctx, uint32_t ms)
{
    (void)ctx;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
    else
    {
        vso_hal_system_delay_ms(ms);
    }
}

static void os_delay_until_ms(void *ctx, uint32_t *last_wake_ms, uint32_t period_ms)
{
    (void)ctx;
    TickType_t wake = pdMS_TO_TICKS(*last_wake_ms);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(period_ms));
    *last_wake_ms = (uint32_t)(wake * portTICK_PERIOD_MS);
}

static void os_enter_critical(void *ctx)
{
    (void)ctx;
    taskENTER_CRITICAL();
}

static void os_exit_critical(void *ctx)
{
    (void)ctx;
    taskEXIT_CRITICAL();
}

static vso_os_sem_t *os_sem_create_binary(void *ctx)
{
    (void)ctx;
    return (vso_os_sem_t *)xSemaphoreCreateBinary();
}

static bool os_sem_take(void *ctx, vso_os_sem_t *sem, uint32_t timeout_ms)
{
    (void)ctx;
    if (sem == NULL)
    {
        return false;
    }
    return xSemaphoreTake((SemaphoreHandle_t)sem, to_ticks(timeout_ms)) == pdTRUE;
}

static void os_sem_give(void *ctx, vso_os_sem_t *sem)
{
    (void)ctx;
    if (sem != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)sem);
    }
}

static void os_sem_give_from_isr(void *ctx, vso_os_sem_t *sem)
{
    (void)ctx;
    if (sem != NULL)
    {
        BaseType_t woken = pdFALSE;
        (void)xSemaphoreGiveFromISR((SemaphoreHandle_t)sem, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static vso_os_mutex_t *os_mutex_create(void *ctx)
{
    (void)ctx;
    return (vso_os_mutex_t *)xSemaphoreCreateMutex();
}

static bool os_mutex_lock(void *ctx, vso_os_mutex_t *mutex, uint32_t timeout_ms)
{
    (void)ctx;
    if (mutex == NULL)
    {
        return true;
    }
    return xSemaphoreTake((SemaphoreHandle_t)mutex, to_ticks(timeout_ms)) == pdTRUE;
}

static void os_mutex_unlock(void *ctx, vso_os_mutex_t *mutex)
{
    (void)ctx;
    if (mutex != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)mutex);
    }
}

static vso_os_queue_t *os_queue_create(void *ctx, size_t capacity, size_t item_size)
{
    (void)ctx;
    return (vso_os_queue_t *)xQueueCreate((UBaseType_t)capacity, (UBaseType_t)item_size);
}

static bool os_queue_send(void *ctx, vso_os_queue_t *queue, const void *item, uint32_t timeout_ms)
{
    (void)ctx;
    if (queue == NULL || item == NULL)
    {
        return false;
    }
    return xQueueSend((QueueHandle_t)queue, item, to_ticks(timeout_ms)) == pdPASS;
}

static bool os_queue_receive(void *ctx, vso_os_queue_t *queue, void *item_out, uint32_t timeout_ms)
{
    (void)ctx;
    if (queue == NULL || item_out == NULL)
    {
        return false;
    }
    return xQueueReceive((QueueHandle_t)queue, item_out, to_ticks(timeout_ms)) == pdPASS;
}

static vso_os_task_t *os_task_create(
    void          *ctx,
    vso_os_task_fn entry,
    const char    *name,
    uint32_t       stack_words,
    void          *arg,
    uint32_t       priority)
{
    (void)ctx;
    TaskHandle_t handle = NULL;
    if (xTaskCreate(entry, name, (configSTACK_DEPTH_TYPE)stack_words, arg,
                    (UBaseType_t)(tskIDLE_PRIORITY + priority), &handle) != pdPASS)
    {
        return NULL;
    }
    return (vso_os_task_t *)handle;
}

static vso_os_task_t *os_task_current(void *ctx)
{
    (void)ctx;
    return (vso_os_task_t *)xTaskGetCurrentTaskHandle();
}

static uint32_t os_task_notify_take(void *ctx, uint32_t timeout_ms)
{
    (void)ctx;
    return (uint32_t)ulTaskNotifyTake(pdTRUE, to_ticks(timeout_ms));
}

static void os_task_notify_give(void *ctx, vso_os_task_t *task)
{
    (void)ctx;
    if (task != NULL)
    {
        (void)xTaskNotifyGive((TaskHandle_t)task);
    }
}

static void os_task_notify_give_from_isr(void *ctx, vso_os_task_t *task)
{
    (void)ctx;
    if (task != NULL)
    {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR((TaskHandle_t)task, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static void os_get_heap_stats(void *ctx, vso_os_heap_stats_t *out)
{
    (void)ctx;
    if (out != NULL)
    {
        out->free_bytes          = (uint32_t)xPortGetFreeHeapSize();
        out->min_ever_free_bytes = (uint32_t)xPortGetMinimumEverFreeHeapSize();
    }
}

static uint16_t os_get_task_stack_hwm(void *ctx, vso_os_task_t *task)
{
    (void)ctx;
    return (uint16_t)uxTaskGetStackHighWaterMark((TaskHandle_t)task);
}

static const vso_hal_os_ops_t kFreeRtosOsOps = {
    .is_scheduler_running      = os_is_scheduler_running,
    .start_scheduler           = os_start_scheduler,
    .now_ms                    = os_now_ms,
    .delay_ms                  = os_delay_ms,
    .delay_until_ms            = os_delay_until_ms,
    .enter_critical            = os_enter_critical,
    .exit_critical             = os_exit_critical,
    .sem_create_binary         = os_sem_create_binary,
    .sem_take                  = os_sem_take,
    .sem_give                  = os_sem_give,
    .sem_give_from_isr         = os_sem_give_from_isr,
    .mutex_create              = os_mutex_create,
    .mutex_lock                = os_mutex_lock,
    .mutex_unlock              = os_mutex_unlock,
    .queue_create              = os_queue_create,
    .queue_send                = os_queue_send,
    .queue_receive             = os_queue_receive,
    .task_create               = os_task_create,
    .task_current              = os_task_current,
    .task_notify_take          = os_task_notify_take,
    .task_notify_give          = os_task_notify_give,
    .task_notify_give_from_isr = os_task_notify_give_from_isr,
    .get_heap_stats            = os_get_heap_stats,
    .get_task_stack_hwm        = os_get_task_stack_hwm
};

vso_hal_os_t vso_os_freertos_interface(void)
{
    vso_hal_os_t os = { .ops = &kFreeRtosOsOps, .ctx = NULL };
    return os;
}

/* ==== FreeRTOS Kernel Fatal Hooks (translated cleanly to board hook) ===== */

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    char msg[96];
    (void)snprintf(msg, sizeof(msg), "\r\n[VSO][FATAL] Stack overflow in task: %s",
                   (pcTaskName != NULL) ? pcTaskName : "?");
    vso_board_on_os_fatal(msg);
}

void vApplicationMallocFailedHook(void)
{
    vso_board_on_os_fatal("\r\n[VSO][FATAL] FreeRTOS heap allocation failed");
}
