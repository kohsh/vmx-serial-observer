/**
 * @file os.h
 * @brief Standalone portable OS abstraction interface with opaque handles and
 *        backend factory.
 *
 * Completely separate from hardware abstraction (`vmxdeck::client_hal_if`).
 * Isolates both portable peripheral drivers and application tasks from any
 * concrete RTOS headers (FreeRTOS, Zephyr, CMSIS-RTOS2, etc.), handle types, or
 * kernel syscalls. Concrete OS backends implement the `vmxDeckOsCreate()` factory
 * behind `vmxdeck::client_os` based on `VMXDECK_OS_BACKEND`.
 *
 * @defgroup vmxdeck_client_os Portable Client OS Abstraction Layer
 * @brief Target-swappable C11 client OS interface (`vmxdeck::client_os_if`) and
 *        backend implementations (`vmxdeck::client_os`, currently FreeRTOS via
 *        `VMXDECK_OS_BACKEND=freertos`).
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
#define VMXDECK_OS_WAIT_FOREVER (0xFFFFFFFFU)

/* ==== Macros ============================================================== */

/**
 * @brief Evaluates to true when @p pOs is bound and its vtable implements
 *        operation @p op.
 *
 * Shared null-check used by every `vmxDeckOs*()` dispatch wrapper below so an
 * unbound handle or a backend lacking an operation degrades to the wrapper's
 * documented default instead of faulting.
 *
 * @param pOs Pointer to a `vmxDeckOs_t` (may be NULL).
 * @param op  Name of the `vmxDeckOsOps_t` member to check.
 */
#define VMXDECK_OS_HAS_OP(pOs, op)                                             \
    (((pOs) != NULL) && ((pOs)->pOps != NULL) && ((pOs)->pOps->op != NULL))

/* ==== Types =============================================================== */

/** @name Strongly-Typed Opaque OS Handle Types
 * Incomplete struct declarations hiding concrete OS handle implementations.
 * @{ */
/** Opaque mutual-exclusion lock handle. */
typedef struct vmxDeckOsMutex vmxDeckOsMutex_t;
/** Opaque binary semaphore handle. */
typedef struct vmxDeckOsSem vmxDeckOsSem_t;
/** Opaque FIFO message queue handle. */
typedef struct vmxDeckOsQueue vmxDeckOsQueue_t;
/** Opaque OS task/thread handle. */
typedef struct vmxDeckOsTask vmxDeckOsTask_t;
/** @} */

/** @brief Portable task entry point signature. */
typedef void (*vmxDeckOsTaskFn_t)(void *pArg);

/** @brief Portable OS heap telemetry snapshot. */
typedef struct vmxDeckOsHeapStats
{
    /** Current free OS heap in bytes. */
    uint32_t freeBytes;
    /** Minimum free OS heap recorded since boot. */
    uint32_t minEverFreeBytes;
} vmxDeckOsHeapStats_t;

/**
 * @brief Operations table for OS scheduling, timing, synchronization, and
 *        telemetry.
 */
typedef struct vmxDeckOsOps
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
    vmxDeckOsSem_t *(*semCreateBinary)(void *pCtx);
    bool (*semTake)(void *pCtx, vmxDeckOsSem_t *pSem, uint32_t timeoutMs);
    void (*semGive)(void *pCtx, vmxDeckOsSem_t *pSem);
    void (*semGiveFromIsr)(void *pCtx, vmxDeckOsSem_t *pSem);

    /* Mutexes */
    vmxDeckOsMutex_t *(*mutexCreate)(void *pCtx);
    bool (*mutexLock)(void *pCtx, vmxDeckOsMutex_t *pMutex, uint32_t timeoutMs);
    void (*mutexUnlock)(void *pCtx, vmxDeckOsMutex_t *pMutex);

    /* Queues */
    vmxDeckOsQueue_t
        *(*queueCreate)(void *pCtx, size_t capacity, size_t itemSize);
    bool (*queueSend)(
        void             *pCtx,
        vmxDeckOsQueue_t *pQueue,
        const void       *pItem,
        uint32_t          timeoutMs
    );
    bool (*queueReceive)(
        void             *pCtx,
        vmxDeckOsQueue_t *pQueue,
        void             *pItemOut,
        uint32_t          timeoutMs
    );

    /* Tasks & Direct Notifications */
    vmxDeckOsTask_t *(*taskCreate)(
        void             *pCtx,
        vmxDeckOsTaskFn_t entry,
        const char       *pName,
        uint32_t          stackWords,
        void             *pArg,
        uint32_t          priority
    );
    vmxDeckOsTask_t *(*taskCurrent)(void *pCtx);
    uint32_t (*taskNotifyTake)(void *pCtx, uint32_t timeoutMs);
    void (*taskNotifyGive)(void *pCtx, vmxDeckOsTask_t *pTask);
    void (*taskNotifyGiveFromIsr)(void *pCtx, vmxDeckOsTask_t *pTask);

    /* Telemetry */
    void (*getHeapStats)(void *pCtx, vmxDeckOsHeapStats_t *pOutStats);
    uint16_t (*getTaskStackHwm)(void *pCtx, vmxDeckOsTask_t *pTask);
} vmxDeckOsOps_t;

/** @brief Bound OS interface handle (vtable + optional backend context). */
typedef struct vmxDeckOs
{
    /** Operations vtable. */
    const vmxDeckOsOps_t *pOps;
    /** Optional OS backend context pointer. */
    void *pCtx;
} vmxDeckOs_t;

/**
 * @brief Optional runtime callbacks injected into `vmxDeckOsCreate()`.
 *
 * Keeps `vmxdeck::client_os` completely decoupled from `vmxdeck::client_hal` and board
 * fatal-halt routines while allowing `vmxDeckOsNowMs()` / `vmxDeckOsDelayMs()` before
 * the scheduler starts and forwarding fatal OS errors to the application.
 */
typedef struct vmxDeckOsConfig
{
    /** @brief Optional pre-scheduler millisecond clock reader (may be NULL). */
    uint32_t (*preSchedNowMs)(void);
    /** @brief Optional pre-scheduler busy-wait millisecond delay (may be NULL). */
    void (*preSchedDelayMs)(uint32_t ms);
    /** @brief Optional fatal-condition handler (e.g. stack overflow, OOM). */
    void (*onFatal)(void *pCtx, const char *pReason);
    /** @brief Opaque caller context passed back to @ref onFatal. */
    void *pFatalCtx;
} vmxDeckOsConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Platform OS factory returning the active `vmxDeckOs_t` backend selected
 *        by CMake (`VMXDECK_OS_BACKEND`).
 *
 * Implemented by the linked `vmxdeck::client_os` backend library
 * (e.g. `src/client_os/freertos/os_freertos.c`).
 *
 * @param pCfg Optional configuration supplying pre-scheduler timing and
 *             fatal-handling callbacks (copied internally; may be NULL).
 */
vmxDeckOs_t vmxDeckOsCreate(const vmxDeckOsConfig_t *pCfg);

static inline bool
vmxDeckOsIsSchedulerRunning(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, isSchedulerRunning))
    {
        return pOs->pOps->isSchedulerRunning(pOs->pCtx);
    }
    return false;
}

static inline void
vmxDeckOsStartScheduler(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, startScheduler))
    {
        pOs->pOps->startScheduler(pOs->pCtx);
    }
}

static inline uint32_t
vmxDeckOsNowMs(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, nowMs))
    {
        return pOs->pOps->nowMs(pOs->pCtx);
    }
    return 0U;
}

static inline void
vmxDeckOsDelayMs(
    const vmxDeckOs_t *pOs,
    uint32_t           ms
)
{
    if (VMXDECK_OS_HAS_OP(pOs, delayMs))
    {
        pOs->pOps->delayMs(pOs->pCtx, ms);
    }
}

static inline void
vmxDeckOsDelayUntilMs(
    const vmxDeckOs_t *pOs,
    uint32_t          *pLastWakeMs,
    uint32_t           periodMs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, delayUntilMs) && pLastWakeMs != NULL)
    {
        pOs->pOps->delayUntilMs(pOs->pCtx, pLastWakeMs, periodMs);
    }
}

static inline void
vmxDeckOsEnterCritical(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, enterCritical))
    {
        pOs->pOps->enterCritical(pOs->pCtx);
    }
}

static inline void
vmxDeckOsExitCritical(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, exitCritical))
    {
        pOs->pOps->exitCritical(pOs->pCtx);
    }
}

static inline vmxDeckOsSem_t *
vmxDeckOsSemCreateBinary(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, semCreateBinary))
    {
        return pOs->pOps->semCreateBinary(pOs->pCtx);
    }
    return NULL;
}

static inline bool
vmxDeckOsSemTake(
    const vmxDeckOs_t *pOs,
    vmxDeckOsSem_t    *pSem,
    uint32_t           timeoutMs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, semTake) && pSem != NULL)
    {
        return pOs->pOps->semTake(pOs->pCtx, pSem, timeoutMs);
    }
    return false;
}

static inline void
vmxDeckOsSemGive(
    const vmxDeckOs_t *pOs,
    vmxDeckOsSem_t    *pSem
)
{
    if (VMXDECK_OS_HAS_OP(pOs, semGive) && pSem != NULL)
    {
        pOs->pOps->semGive(pOs->pCtx, pSem);
    }
}

static inline void
vmxDeckOsSemGiveFromIsr(
    const vmxDeckOs_t *pOs,
    vmxDeckOsSem_t    *pSem
)
{
    if (VMXDECK_OS_HAS_OP(pOs, semGiveFromIsr) && pSem != NULL)
    {
        pOs->pOps->semGiveFromIsr(pOs->pCtx, pSem);
    }
}

static inline vmxDeckOsMutex_t *
vmxDeckOsMutexCreate(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, mutexCreate))
    {
        return pOs->pOps->mutexCreate(pOs->pCtx);
    }
    return NULL;
}

static inline bool
vmxDeckOsMutexLock(
    const vmxDeckOs_t *pOs,
    vmxDeckOsMutex_t  *pMutex,
    uint32_t           timeoutMs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, mutexLock) && pMutex != NULL)
    {
        return pOs->pOps->mutexLock(pOs->pCtx, pMutex, timeoutMs);
    }
    return true;
}

static inline void
vmxDeckOsMutexUnlock(
    const vmxDeckOs_t *pOs,
    vmxDeckOsMutex_t  *pMutex
)
{
    if (VMXDECK_OS_HAS_OP(pOs, mutexUnlock) && pMutex != NULL)
    {
        pOs->pOps->mutexUnlock(pOs->pCtx, pMutex);
    }
}

static inline vmxDeckOsQueue_t *
vmxDeckOsQueueCreate(
    const vmxDeckOs_t *pOs,
    size_t             capacity,
    size_t             itemSize
)
{
    if (VMXDECK_OS_HAS_OP(pOs, queueCreate))
    {
        return pOs->pOps->queueCreate(pOs->pCtx, capacity, itemSize);
    }
    return NULL;
}

static inline bool
vmxDeckOsQueueSend(
    const vmxDeckOs_t *pOs,
    vmxDeckOsQueue_t  *pQueue,
    const void        *pItem,
    uint32_t           timeoutMs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, queueSend) && pQueue != NULL)
    {
        return pOs->pOps->queueSend(pOs->pCtx, pQueue, pItem, timeoutMs);
    }
    return false;
}

static inline bool
vmxDeckOsQueueReceive(
    const vmxDeckOs_t *pOs,
    vmxDeckOsQueue_t  *pQueue,
    void              *pItemOut,
    uint32_t           timeoutMs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, queueReceive) && pQueue != NULL)
    {
        return pOs->pOps->queueReceive(pOs->pCtx, pQueue, pItemOut, timeoutMs);
    }
    return false;
}

static inline vmxDeckOsTask_t *
vmxDeckOsTaskCreate(
    const vmxDeckOs_t *pOs,
    vmxDeckOsTaskFn_t  entry,
    const char        *pName,
    uint32_t           stackWords,
    void              *pArg,
    uint32_t           priority
)
{
    if (VMXDECK_OS_HAS_OP(pOs, taskCreate))
    {
        return pOs->pOps->taskCreate(
            pOs->pCtx, entry, pName, stackWords, pArg, priority
        );
    }
    return NULL;
}

static inline vmxDeckOsTask_t *
vmxDeckOsTaskCurrent(
    const vmxDeckOs_t *pOs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, taskCurrent))
    {
        return pOs->pOps->taskCurrent(pOs->pCtx);
    }
    return NULL;
}

static inline uint32_t
vmxDeckOsTaskNotifyTake(
    const vmxDeckOs_t *pOs,
    uint32_t           timeoutMs
)
{
    if (VMXDECK_OS_HAS_OP(pOs, taskNotifyTake))
    {
        return pOs->pOps->taskNotifyTake(pOs->pCtx, timeoutMs);
    }
    return 0U;
}

static inline void
vmxDeckOsTaskNotifyGive(
    const vmxDeckOs_t *pOs,
    vmxDeckOsTask_t   *pTask
)
{
    if (VMXDECK_OS_HAS_OP(pOs, taskNotifyGive) && pTask != NULL)
    {
        pOs->pOps->taskNotifyGive(pOs->pCtx, pTask);
    }
}

static inline void
vmxDeckOsTaskNotifyGiveFromIsr(
    const vmxDeckOs_t *pOs,
    vmxDeckOsTask_t   *pTask
)
{
    if (VMXDECK_OS_HAS_OP(pOs, taskNotifyGiveFromIsr) && pTask != NULL)
    {
        pOs->pOps->taskNotifyGiveFromIsr(pOs->pCtx, pTask);
    }
}

static inline void
vmxDeckOsGetHeapStats(
    const vmxDeckOs_t    *pOs,
    vmxDeckOsHeapStats_t *pOutStats
)
{
    if (pOutStats != NULL)
    {
        pOutStats->freeBytes        = 0U;
        pOutStats->minEverFreeBytes = 0U;
    }
    if (VMXDECK_OS_HAS_OP(pOs, getHeapStats) && pOutStats != NULL)
    {
        pOs->pOps->getHeapStats(pOs->pCtx, pOutStats);
    }
}

static inline uint16_t
vmxDeckOsGetTaskStackHwm(
    const vmxDeckOs_t *pOs,
    vmxDeckOsTask_t   *pTask
)
{
    if (VMXDECK_OS_HAS_OP(pOs, getTaskStackHwm))
    {
        return pOs->pOps->getTaskStackHwm(pOs->pCtx, pTask);
    }
    return 0U;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_os */
