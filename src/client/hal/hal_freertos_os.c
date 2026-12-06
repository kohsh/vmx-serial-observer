/**
 * @file hal_freertos_os.c
 * @brief FreeRTOS implementation of `vso_hal_os_ops_t` (zero mutable globals).
 */
#include "hal_freertos_os.h"

#include <stm32f4xx_hal.h>
#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>

static void os_delay_ms(void *ctx, uint32_t ms)
{
    (void)ctx;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
    else
    {
        HAL_Delay(ms);
    }
}

static bool os_is_scheduler_running(void *ctx)
{
    (void)ctx;
    return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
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

static bool os_sem_take(void *ctx, void *sem, uint32_t timeout_ms)
{
    (void)ctx;
    if (sem == NULL)
    {
        return false;
    }
    return xSemaphoreTake((SemaphoreHandle_t)sem, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

static void os_sem_give(void *ctx, void *sem)
{
    (void)ctx;
    if (sem != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)sem);
    }
}

static void os_sem_give_from_isr(void *ctx, void *sem)
{
    (void)ctx;
    if (sem != NULL)
    {
        BaseType_t woken = pdFALSE;
        (void)xSemaphoreGiveFromISR((SemaphoreHandle_t)sem, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static bool os_mutex_lock(void *ctx, void *mutex, uint32_t timeout_ms)
{
    (void)ctx;
    if (mutex == NULL)
    {
        return true;
    }
    return xSemaphoreTake((SemaphoreHandle_t)mutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

static void os_mutex_unlock(void *ctx, void *mutex)
{
    (void)ctx;
    if (mutex != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)mutex);
    }
}

static void os_notify_task_from_isr(void *ctx, void *task)
{
    (void)ctx;
    if (task != NULL)
    {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR((TaskHandle_t)task, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static const vso_hal_os_ops_t kFreeRtosOsOps = {
    .delay_ms             = os_delay_ms,
    .is_scheduler_running = os_is_scheduler_running,
    .enter_critical       = os_enter_critical,
    .exit_critical        = os_exit_critical,
    .sem_take             = os_sem_take,
    .sem_give             = os_sem_give,
    .sem_give_from_isr    = os_sem_give_from_isr,
    .mutex_lock           = os_mutex_lock,
    .mutex_unlock         = os_mutex_unlock,
    .notify_task_from_isr = os_notify_task_from_isr
};

vso_hal_os_t vso_stm32_freertos_os(void)
{
    vso_hal_os_t os = { .ops = &kFreeRtosOsOps, .ctx = NULL };
    return os;
}
