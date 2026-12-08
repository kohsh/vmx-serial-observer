/**
 * @file os.h
 * @brief Standalone portable OS abstraction interface with opaque handles and
 *        backend factory.
 *
 * Completely separate from hardware abstraction (`vso::client_hal_if`).
 * Isolates both portable peripheral drivers and application tasks from any
 * concrete RTOS headers (FreeRTOS, Zephyr, CMSIS-RTOS2, etc.), handle types, or
 * kernel syscalls. Concrete OS backends implement the `vsoOsCreate()` factory
 * behind `vso::client_os` based on `VSO_OS_BACKEND`.
 *
 * @defgroup vso_client_os Portable Client OS Abstraction Layer
 * @brief Target-swappable C11 client OS interface (`vso::client_os_if`) and
 *        backend implementations (`vso::client_os`, currently FreeRTOS via
 *        `VSO_OS_BACKEND=freertos`).
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Sentinel timeout indicating an indefinite blocking wait. */
#define VSO_OS_WAIT_FOREVER (0xFFFFFFFFU)

/* ==== Types =============================================================== */

/** @name Strongly-Typed Opaque OS Handle Types
 * Incomplete struct declarations hiding concrete OS handle implementations.
 * @{ */
/** Opaque mutual-exclusion lock handle. */
typedef struct vsoOsMutex vsoOsMutex_t;
/** Opaque binary semaphore handle. */
typedef struct vsoOsSem vsoOsSem_t;
/** Opaque FIFO message queue handle. */
typedef struct vsoOsQueue vsoOsQueue_t;
/** Opaque OS task/thread handle. */
typedef struct vsoOsTask vsoOsTask_t;
/** @} */

/** @brief Portable task entry point signature. */
typedef void (*vsoOsTaskFn_t)(void *pArg);

/** @brief Portable OS heap telemetry snapshot. */
typedef struct vsoOsHeapStats
{
    /** Current free OS heap in bytes. */
    uint32_t freeBytes;
    /** Minimum free OS heap recorded since boot. */
    uint32_t minEverFreeBytes;
} vsoOsHeapStats_t;

/**
 * @brief Operations table for OS scheduling, timing, synchronization, and
 *        telemetry.
 */
typedef struct vsoOsOps
{
    /* Timing & Scheduler */
    bool (*isSchedulerRunning)(void *pCtx);
    void (*startScheduler)(void *pCtx);
    uint32_t (*nowMs)(void *pCtx);
    void (*delayMs)(void *pCtx, uint32_t ms);
    void (*delayUntilMs)(void *pCtx, uint32_t *pLastWakeMs, uint32_t periodMs);
    void (*enterCritical)(void *pCtx);
    void (*exitCritical)(void *pCtx);

    /* Binary Semaphores */
    vsoOsSem_t *(*semCreateBinary)(void *pCtx);
    bool (*semTake)(void *pCtx, vsoOsSem_t *pSem, uint32_t timeoutMs);
    void (*semGive)(void *pCtx, vsoOsSem_t *pSem);
    void (*semGiveFromIsr)(void *pCtx, vsoOsSem_t *pSem);

    /* Mutexes */
    vsoOsMutex_t *(*mutexCreate)(void *pCtx);
    bool (*mutexLock)(void *pCtx, vsoOsMutex_t *pMutex, uint32_t timeoutMs);
    void (*mutexUnlock)(void *pCtx, vsoOsMutex_t *pMutex);

    /* Queues */
    vsoOsQueue_t *(*queueCreate)(void *pCtx, size_t capacity, size_t itemSize);
    bool (*queueSend)(
        void         *pCtx,
        vsoOsQueue_t *pQueue,
        const void   *pItem,
        uint32_t      timeoutMs
    );
    bool (*queueReceive)(
        void         *pCtx,
        vsoOsQueue_t *pQueue,
        void         *pItemOut,
        uint32_t      timeoutMs
    );

    /* Tasks & Direct Notifications */
    vsoOsTask_t *(*taskCreate)(
        void         *pCtx,
        vsoOsTaskFn_t entry,
        const char   *pName,
        uint32_t      stackWords,
        void         *pArg,
        uint32_t      priority
    );
    vsoOsTask_t *(*taskCurrent)(void *pCtx);
    uint32_t (*taskNotifyTake)(void *pCtx, uint32_t timeoutMs);
    void (*taskNotifyGive)(void *pCtx, vsoOsTask_t *pTask);
    void (*taskNotifyGiveFromIsr)(void *pCtx, vsoOsTask_t *pTask);

    /* Telemetry */
    void (*getHeapStats)(void *pCtx, vsoOsHeapStats_t *pOutStats);
    uint16_t (*getTaskStackHwm)(void *pCtx, vsoOsTask_t *pTask);
} vsoOsOps_t;

/** @brief Bound OS interface handle (vtable + optional backend context). */
typedef struct vsoOs
{
    /** Operations vtable. */
    const vsoOsOps_t *pOps;
    /** Optional OS backend context pointer. */
    void *pCtx;
} vsoOs_t;

/**
 * @brief Optional runtime callbacks injected into `vsoOsCreate()`.
 *
 * Keeps `vso::client_os` completely decoupled from `vso::client_hal` and board
 * fatal-halt routines while allowing `vsoOsNowMs()` / `vsoOsDelayMs()` before
 * the scheduler starts and forwarding fatal OS errors to the application.
 */
typedef struct vsoOsConfig
{
    /** @brief Optional pre-scheduler millisecond clock reader (may be NULL). */
    uint32_t (*preSchedNowMs)(void);
    /** @brief Optional pre-scheduler busy-wait millisecond delay (may be NULL). */
    void (*preSchedDelayMs)(uint32_t ms);
    /** @brief Optional fatal-condition handler (e.g. stack overflow, OOM). */
    void (*onFatal)(void *pCtx, const char *pReason);
    /** @brief Opaque caller context passed back to @ref onFatal. */
    void *pFatalCtx;
} vsoOsConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Platform OS factory returning the active `vsoOs_t` backend selected
 *        by CMake (`VSO_OS_BACKEND`).
 *
 * Implemented by the linked `vso::client_os` backend library
 * (e.g. `src/client_os/freertos/os_freertos.c`).
 *
 * @param pCfg Optional configuration supplying pre-scheduler timing and
 *             fatal-handling callbacks (copied internally; may be NULL).
 */
vsoOs_t vsoOsCreate(const vsoOsConfig_t *pCfg);

static inline bool
vsoOsIsSchedulerRunning(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL &&
        pOs->pOps->isSchedulerRunning != NULL)
    {
        return pOs->pOps->isSchedulerRunning(pOs->pCtx);
    }
    return false;
}

static inline void
vsoOsStartScheduler(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->startScheduler != NULL)
    {
        pOs->pOps->startScheduler(pOs->pCtx);
    }
}

static inline uint32_t
vsoOsNowMs(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->nowMs != NULL)
    {
        return pOs->pOps->nowMs(pOs->pCtx);
    }
    return 0U;
}

static inline void
vsoOsDelayMs(
    const vsoOs_t *pOs,
    uint32_t       ms
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->delayMs != NULL)
    {
        pOs->pOps->delayMs(pOs->pCtx, ms);
    }
}

static inline void
vsoOsDelayUntilMs(
    const vsoOs_t *pOs,
    uint32_t      *pLastWakeMs,
    uint32_t       periodMs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->delayUntilMs != NULL &&
        pLastWakeMs != NULL)
    {
        pOs->pOps->delayUntilMs(pOs->pCtx, pLastWakeMs, periodMs);
    }
}

static inline void
vsoOsEnterCritical(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->enterCritical != NULL)
    {
        pOs->pOps->enterCritical(pOs->pCtx);
    }
}

static inline void
vsoOsExitCritical(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->exitCritical != NULL)
    {
        pOs->pOps->exitCritical(pOs->pCtx);
    }
}

static inline vsoOsSem_t *
vsoOsSemCreateBinary(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->semCreateBinary != NULL)
    {
        return pOs->pOps->semCreateBinary(pOs->pCtx);
    }
    return NULL;
}

static inline bool
vsoOsSemTake(
    const vsoOs_t *pOs,
    vsoOsSem_t    *pSem,
    uint32_t       timeoutMs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->semTake != NULL &&
        pSem != NULL)
    {
        return pOs->pOps->semTake(pOs->pCtx, pSem, timeoutMs);
    }
    return false;
}

static inline void
vsoOsSemGive(
    const vsoOs_t *pOs,
    vsoOsSem_t    *pSem
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->semGive != NULL &&
        pSem != NULL)
    {
        pOs->pOps->semGive(pOs->pCtx, pSem);
    }
}

static inline void
vsoOsSemGiveFromIsr(
    const vsoOs_t *pOs,
    vsoOsSem_t    *pSem
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->semGiveFromIsr != NULL &&
        pSem != NULL)
    {
        pOs->pOps->semGiveFromIsr(pOs->pCtx, pSem);
    }
}

static inline vsoOsMutex_t *
vsoOsMutexCreate(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->mutexCreate != NULL)
    {
        return pOs->pOps->mutexCreate(pOs->pCtx);
    }
    return NULL;
}

static inline bool
vsoOsMutexLock(
    const vsoOs_t *pOs,
    vsoOsMutex_t  *pMutex,
    uint32_t       timeoutMs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->mutexLock != NULL &&
        pMutex != NULL)
    {
        return pOs->pOps->mutexLock(pOs->pCtx, pMutex, timeoutMs);
    }
    return true;
}

static inline void
vsoOsMutexUnlock(
    const vsoOs_t *pOs,
    vsoOsMutex_t  *pMutex
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->mutexUnlock != NULL &&
        pMutex != NULL)
    {
        pOs->pOps->mutexUnlock(pOs->pCtx, pMutex);
    }
}

static inline vsoOsQueue_t *
vsoOsQueueCreate(
    const vsoOs_t *pOs,
    size_t         capacity,
    size_t         itemSize
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->queueCreate != NULL)
    {
        return pOs->pOps->queueCreate(pOs->pCtx, capacity, itemSize);
    }
    return NULL;
}

static inline bool
vsoOsQueueSend(
    const vsoOs_t *pOs,
    vsoOsQueue_t  *pQueue,
    const void    *pItem,
    uint32_t       timeoutMs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->queueSend != NULL &&
        pQueue != NULL)
    {
        return pOs->pOps->queueSend(pOs->pCtx, pQueue, pItem, timeoutMs);
    }
    return false;
}

static inline bool
vsoOsQueueReceive(
    const vsoOs_t *pOs,
    vsoOsQueue_t  *pQueue,
    void          *pItemOut,
    uint32_t       timeoutMs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->queueReceive != NULL &&
        pQueue != NULL)
    {
        return pOs->pOps->queueReceive(pOs->pCtx, pQueue, pItemOut, timeoutMs);
    }
    return false;
}

static inline vsoOsTask_t *
vsoOsTaskCreate(
    const vsoOs_t *pOs,
    vsoOsTaskFn_t  entry,
    const char    *pName,
    uint32_t       stackWords,
    void          *pArg,
    uint32_t       priority
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->taskCreate != NULL)
    {
        return pOs->pOps->taskCreate(
            pOs->pCtx, entry, pName, stackWords, pArg, priority
        );
    }
    return NULL;
}

static inline vsoOsTask_t *
vsoOsTaskCurrent(
    const vsoOs_t *pOs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->taskCurrent != NULL)
    {
        return pOs->pOps->taskCurrent(pOs->pCtx);
    }
    return NULL;
}

static inline uint32_t
vsoOsTaskNotifyTake(
    const vsoOs_t *pOs,
    uint32_t       timeoutMs
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->taskNotifyTake != NULL)
    {
        return pOs->pOps->taskNotifyTake(pOs->pCtx, timeoutMs);
    }
    return 0U;
}

static inline void
vsoOsTaskNotifyGive(
    const vsoOs_t *pOs,
    vsoOsTask_t   *pTask
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->taskNotifyGive != NULL &&
        pTask != NULL)
    {
        pOs->pOps->taskNotifyGive(pOs->pCtx, pTask);
    }
}

static inline void
vsoOsTaskNotifyGiveFromIsr(
    const vsoOs_t *pOs,
    vsoOsTask_t   *pTask
)
{
    if (pOs != NULL && pOs->pOps != NULL &&
        pOs->pOps->taskNotifyGiveFromIsr != NULL && pTask != NULL)
    {
        pOs->pOps->taskNotifyGiveFromIsr(pOs->pCtx, pTask);
    }
}

static inline void
vsoOsGetHeapStats(
    const vsoOs_t    *pOs,
    vsoOsHeapStats_t *pOutStats
)
{
    if (pOutStats != NULL)
    {
        pOutStats->freeBytes        = 0U;
        pOutStats->minEverFreeBytes = 0U;
    }
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->getHeapStats != NULL &&
        pOutStats != NULL)
    {
        pOs->pOps->getHeapStats(pOs->pCtx, pOutStats);
    }
}

static inline uint16_t
vsoOsGetTaskStackHwm(
    const vsoOs_t *pOs,
    vsoOsTask_t   *pTask
)
{
    if (pOs != NULL && pOs->pOps != NULL && pOs->pOps->getTaskStackHwm != NULL)
    {
        return pOs->pOps->getTaskStackHwm(pOs->pCtx, pTask);
    }
    return 0U;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_os */
