/**
 * @file os.h
 * @brief Portable RTOS synchronization, timing, and ISR notification interface for drivers.
 *
 * Isolates portable drivers from FreeRTOS headers and static handles; concrete RTOS
 * handles live in the application's global object tree and are injected as opaque pointers.
 *
 * @addtogroup vso_hal_if
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Operations table for OS delay, critical sections, semaphores, mutexes, and task wakeup. */
typedef struct vso_hal_os_ops
{
    void (*delay_ms)(void *ctx, uint32_t ms);
    bool (*is_scheduler_running)(void *ctx);
    void (*enter_critical)(void *ctx);
    void (*exit_critical)(void *ctx);
    bool (*sem_take)(void *ctx, void *sem, uint32_t timeout_ms);
    void (*sem_give)(void *ctx, void *sem);
    void (*sem_give_from_isr)(void *ctx, void *sem);
    bool (*mutex_lock)(void *ctx, void *mutex, uint32_t timeout_ms);
    void (*mutex_unlock)(void *ctx, void *mutex);
    void (*notify_task_from_isr)(void *ctx, void *task);
} vso_hal_os_ops_t;

/** @brief Bound OS operations handle (vtable + optional OS context pointer). */
typedef struct vso_hal_os
{
    const vso_hal_os_ops_t *ops; /**< Operations vtable. */
    void                   *ctx; /**< Optional OS context pointer. */
} vso_hal_os_t;

static inline void vso_hal_os_delay_ms(const vso_hal_os_t *os, uint32_t ms)
{
    if (os != NULL && os->ops != NULL && os->ops->delay_ms != NULL)
    {
        os->ops->delay_ms(os->ctx, ms);
    }
}

static inline bool vso_hal_os_is_scheduler_running(const vso_hal_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->is_scheduler_running != NULL)
    {
        return os->ops->is_scheduler_running(os->ctx);
    }
    return false;
}

static inline void vso_hal_os_enter_critical(const vso_hal_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->enter_critical != NULL)
    {
        os->ops->enter_critical(os->ctx);
    }
}

static inline void vso_hal_os_exit_critical(const vso_hal_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->exit_critical != NULL)
    {
        os->ops->exit_critical(os->ctx);
    }
}

static inline bool vso_hal_os_sem_take(const vso_hal_os_t *os, void *sem, uint32_t timeout_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->sem_take != NULL && sem != NULL)
    {
        return os->ops->sem_take(os->ctx, sem, timeout_ms);
    }
    return false;
}

static inline void vso_hal_os_sem_give(const vso_hal_os_t *os, void *sem)
{
    if (os != NULL && os->ops != NULL && os->ops->sem_give != NULL && sem != NULL)
    {
        os->ops->sem_give(os->ctx, sem);
    }
}

static inline void vso_hal_os_sem_give_from_isr(const vso_hal_os_t *os, void *sem)
{
    if (os != NULL && os->ops != NULL && os->ops->sem_give_from_isr != NULL && sem != NULL)
    {
        os->ops->sem_give_from_isr(os->ctx, sem);
    }
}

static inline bool vso_hal_os_mutex_lock(const vso_hal_os_t *os, void *mutex, uint32_t timeout_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->mutex_lock != NULL && mutex != NULL)
    {
        return os->ops->mutex_lock(os->ctx, mutex, timeout_ms);
    }
    return true;
}

static inline void vso_hal_os_mutex_unlock(const vso_hal_os_t *os, void *mutex)
{
    if (os != NULL && os->ops != NULL && os->ops->mutex_unlock != NULL && mutex != NULL)
    {
        os->ops->mutex_unlock(os->ctx, mutex);
    }
}

static inline void vso_hal_os_notify_task_from_isr(const vso_hal_os_t *os, void *task)
{
    if (os != NULL && os->ops != NULL && os->ops->notify_task_from_isr != NULL && task != NULL)
    {
        os->ops->notify_task_from_isr(os->ctx, task);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal_if */
