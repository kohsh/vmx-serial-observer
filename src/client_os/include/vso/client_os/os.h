/**
 * @file os.h
 * @brief Standalone portable OS abstraction interface with opaque handles and backend factory.
 *
 * Completely separate from hardware abstraction (`vso::client_hal_if`). Isolates both portable
 * peripheral drivers and application tasks from any concrete RTOS headers (FreeRTOS,
 * Zephyr, CMSIS-RTOS2, etc.), handle types, or kernel syscalls. Concrete OS backends
 * implement the `vso_os_create()` factory behind `vso::client_os` based on `VSO_OS_BACKEND`.
 *
 * @defgroup vso_client_os Portable Client OS Abstraction Layer
 * @brief Target-swappable C11 client OS interface (`vso::client_os_if`) and backend implementations
 *        (`vso::client_os`, currently FreeRTOS via `VSO_OS_BACKEND=freertos`).
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Sentinel timeout indicating an indefinite blocking wait. */
#define VSO_OS_WAIT_FOREVER  (0xFFFFFFFFu)

/** @name Strongly-Typed Opaque OS Handle Types
 * Incomplete struct declarations hiding concrete OS handle implementations.
 * @{ */
typedef struct vso_os_mutex vso_os_mutex_t; /**< Opaque mutual-exclusion lock handle. */
typedef struct vso_os_sem   vso_os_sem_t;   /**< Opaque binary semaphore handle. */
typedef struct vso_os_queue vso_os_queue_t; /**< Opaque FIFO message queue handle. */
typedef struct vso_os_task  vso_os_task_t;  /**< Opaque OS task/thread handle. */
/** @} */

/** @brief Portable task entry point signature. */
typedef void (*vso_os_task_fn)(void *arg);

/** @brief Portable OS heap telemetry snapshot. */
typedef struct vso_os_heap_stats
{
    uint32_t free_bytes;          /**< Current free OS heap in bytes. */
    uint32_t min_ever_free_bytes; /**< Minimum free OS heap recorded since boot. */
} vso_os_heap_stats_t;

/** @brief Operations table for OS scheduling, timing, synchronization, and telemetry. */
typedef struct vso_os_ops
{
    /* Timing & Scheduler */
    bool     (*is_scheduler_running)(void *ctx);
    void     (*start_scheduler)(void *ctx);
    uint32_t (*now_ms)(void *ctx);
    void     (*delay_ms)(void *ctx, uint32_t ms);
    void     (*delay_until_ms)(void *ctx, uint32_t *last_wake_ms, uint32_t period_ms);
    void     (*enter_critical)(void *ctx);
    void     (*exit_critical)(void *ctx);

    /* Binary Semaphores */
    vso_os_sem_t *(*sem_create_binary)(void *ctx);
    bool          (*sem_take)(void *ctx, vso_os_sem_t *sem, uint32_t timeout_ms);
    void          (*sem_give)(void *ctx, vso_os_sem_t *sem);
    void          (*sem_give_from_isr)(void *ctx, vso_os_sem_t *sem);

    /* Mutexes */
    vso_os_mutex_t *(*mutex_create)(void *ctx);
    bool            (*mutex_lock)(void *ctx, vso_os_mutex_t *mutex, uint32_t timeout_ms);
    void            (*mutex_unlock)(void *ctx, vso_os_mutex_t *mutex);

    /* Queues */
    vso_os_queue_t *(*queue_create)(void *ctx, size_t capacity, size_t item_size);
    bool            (*queue_send)(void *ctx, vso_os_queue_t *queue, const void *item, uint32_t timeout_ms);
    bool            (*queue_receive)(void *ctx, vso_os_queue_t *queue, void *item_out, uint32_t timeout_ms);

    /* Tasks & Direct Notifications */
    vso_os_task_t *(*task_create)(
        void          *ctx,
        vso_os_task_fn entry,
        const char    *name,
        uint32_t       stack_words,
        void          *arg,
        uint32_t       priority);
    vso_os_task_t *(*task_current)(void *ctx);
    uint32_t       (*task_notify_take)(void *ctx, uint32_t timeout_ms);
    void           (*task_notify_give)(void *ctx, vso_os_task_t *task);
    void           (*task_notify_give_from_isr)(void *ctx, vso_os_task_t *task);

    /* Telemetry */
    void     (*get_heap_stats)(void *ctx, vso_os_heap_stats_t *out);
    uint16_t (*get_task_stack_hwm)(void *ctx, vso_os_task_t *task);
} vso_os_ops_t;

/** @brief Bound OS interface handle (vtable + optional backend context). */
typedef struct vso_os
{
    const vso_os_ops_t *ops; /**< Operations vtable. */
    void               *ctx; /**< Optional OS backend context pointer. */
} vso_os_t;

/**
 * @brief Platform OS factory returning the active `vso_os_t` backend selected by CMake (`VSO_OS_BACKEND`).
 *
 * Implemented by the linked `vso::client_os` backend library (e.g. `src/client_os/freertos/os_freertos.c`).
 */
vso_os_t vso_os_create(void);

/**
 * @brief Application-provided fatal hook invoked on OS-detected fatal conditions (e.g. stack overflow, OOM).
 * @param reason Human-readable fatal description string.
 */
void vso_board_on_os_fatal(const char *reason);

/* ==== Inline Convenience Wrappers ======================================== */

static inline bool vso_os_is_scheduler_running(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->is_scheduler_running != NULL)
    {
        return os->ops->is_scheduler_running(os->ctx);
    }
    return false;
}

static inline void vso_os_start_scheduler(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->start_scheduler != NULL)
    {
        os->ops->start_scheduler(os->ctx);
    }
}

static inline uint32_t vso_os_now_ms(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->now_ms != NULL)
    {
        return os->ops->now_ms(os->ctx);
    }
    return 0u;
}

static inline void vso_os_delay_ms(const vso_os_t *os, uint32_t ms)
{
    if (os != NULL && os->ops != NULL && os->ops->delay_ms != NULL)
    {
        os->ops->delay_ms(os->ctx, ms);
    }
}

static inline void vso_os_delay_until_ms(
    const vso_os_t *os,
    uint32_t       *last_wake_ms,
    uint32_t        period_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->delay_until_ms != NULL && last_wake_ms != NULL)
    {
        os->ops->delay_until_ms(os->ctx, last_wake_ms, period_ms);
    }
}

static inline void vso_os_enter_critical(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->enter_critical != NULL)
    {
        os->ops->enter_critical(os->ctx);
    }
}

static inline void vso_os_exit_critical(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->exit_critical != NULL)
    {
        os->ops->exit_critical(os->ctx);
    }
}

static inline vso_os_sem_t *vso_os_sem_create_binary(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->sem_create_binary != NULL)
    {
        return os->ops->sem_create_binary(os->ctx);
    }
    return NULL;
}

static inline bool vso_os_sem_take(const vso_os_t *os, vso_os_sem_t *sem, uint32_t timeout_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->sem_take != NULL && sem != NULL)
    {
        return os->ops->sem_take(os->ctx, sem, timeout_ms);
    }
    return false;
}

static inline void vso_os_sem_give(const vso_os_t *os, vso_os_sem_t *sem)
{
    if (os != NULL && os->ops != NULL && os->ops->sem_give != NULL && sem != NULL)
    {
        os->ops->sem_give(os->ctx, sem);
    }
}

static inline void vso_os_sem_give_from_isr(const vso_os_t *os, vso_os_sem_t *sem)
{
    if (os != NULL && os->ops != NULL && os->ops->sem_give_from_isr != NULL && sem != NULL)
    {
        os->ops->sem_give_from_isr(os->ctx, sem);
    }
}

static inline vso_os_mutex_t *vso_os_mutex_create(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->mutex_create != NULL)
    {
        return os->ops->mutex_create(os->ctx);
    }
    return NULL;
}

static inline bool vso_os_mutex_lock(const vso_os_t *os, vso_os_mutex_t *mutex, uint32_t timeout_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->mutex_lock != NULL && mutex != NULL)
    {
        return os->ops->mutex_lock(os->ctx, mutex, timeout_ms);
    }
    return true;
}

static inline void vso_os_mutex_unlock(const vso_os_t *os, vso_os_mutex_t *mutex)
{
    if (os != NULL && os->ops != NULL && os->ops->mutex_unlock != NULL && mutex != NULL)
    {
        os->ops->mutex_unlock(os->ctx, mutex);
    }
}

static inline vso_os_queue_t *vso_os_queue_create(
    const vso_os_t *os,
    size_t          capacity,
    size_t          item_size)
{
    if (os != NULL && os->ops != NULL && os->ops->queue_create != NULL)
    {
        return os->ops->queue_create(os->ctx, capacity, item_size);
    }
    return NULL;
}

static inline bool vso_os_queue_send(
    const vso_os_t *os,
    vso_os_queue_t *queue,
    const void     *item,
    uint32_t        timeout_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->queue_send != NULL && queue != NULL)
    {
        return os->ops->queue_send(os->ctx, queue, item, timeout_ms);
    }
    return false;
}

static inline bool vso_os_queue_receive(
    const vso_os_t *os,
    vso_os_queue_t *queue,
    void           *item_out,
    uint32_t        timeout_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->queue_receive != NULL && queue != NULL)
    {
        return os->ops->queue_receive(os->ctx, queue, item_out, timeout_ms);
    }
    return false;
}

static inline vso_os_task_t *vso_os_task_create(
    const vso_os_t *os,
    vso_os_task_fn  entry,
    const char     *name,
    uint32_t        stack_words,
    void           *arg,
    uint32_t        priority)
{
    if (os != NULL && os->ops != NULL && os->ops->task_create != NULL)
    {
        return os->ops->task_create(os->ctx, entry, name, stack_words, arg, priority);
    }
    return NULL;
}

static inline vso_os_task_t *vso_os_task_current(const vso_os_t *os)
{
    if (os != NULL && os->ops != NULL && os->ops->task_current != NULL)
    {
        return os->ops->task_current(os->ctx);
    }
    return NULL;
}

static inline uint32_t vso_os_task_notify_take(const vso_os_t *os, uint32_t timeout_ms)
{
    if (os != NULL && os->ops != NULL && os->ops->task_notify_take != NULL)
    {
        return os->ops->task_notify_take(os->ctx, timeout_ms);
    }
    return 0u;
}

static inline void vso_os_task_notify_give(const vso_os_t *os, vso_os_task_t *task)
{
    if (os != NULL && os->ops != NULL && os->ops->task_notify_give != NULL && task != NULL)
    {
        os->ops->task_notify_give(os->ctx, task);
    }
}

static inline void vso_os_task_notify_give_from_isr(const vso_os_t *os, vso_os_task_t *task)
{
    if (os != NULL && os->ops != NULL && os->ops->task_notify_give_from_isr != NULL && task != NULL)
    {
        os->ops->task_notify_give_from_isr(os->ctx, task);
    }
}

static inline void vso_os_get_heap_stats(const vso_os_t *os, vso_os_heap_stats_t *out)
{
    if (out != NULL)
    {
        out->free_bytes          = 0u;
        out->min_ever_free_bytes = 0u;
    }
    if (os != NULL && os->ops != NULL && os->ops->get_heap_stats != NULL && out != NULL)
    {
        os->ops->get_heap_stats(os->ctx, out);
    }
}

static inline uint16_t vso_os_get_task_stack_hwm(const vso_os_t *os, vso_os_task_t *task)
{
    if (os != NULL && os->ops != NULL && os->ops->get_task_stack_hwm != NULL)
    {
        return os->ops->get_task_stack_hwm(os->ctx, task);
    }
    return 0u;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_os */
