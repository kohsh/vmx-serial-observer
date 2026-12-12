/**
 * @file os_freertos.c
 * @ingroup vmxdeck_client_os
 * @brief FreeRTOS backend implementing `vmxDeckOsCreate()` and `vmxDeckOsOps_t`
 *        (zero globals).
 *
 * Encapsulates all FreeRTOS headers, handle types, and kernel syscalls behind
 * `<vmxdeck/client_os/os.h>`.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_os/os.h>

/* ==== System Includes ===================================================== */
#include <FreeRTOS.h>
#include <queue.h>
#include <semphr.h>
#include <task.h>

/* ==== Standard Library Includes =========================================== */
#include <stdio.h>

/* ==== Forward Declarations ================================================ */

static void       s_reportFatal(const char *pReason);
static TickType_t s_toTicks(uint32_t timeoutMs);
static bool       s_osIsSchedulerRunning(void *pCtx);
static void       s_osStartScheduler(void *pCtx);
static uint32_t   s_osNowMs(void *pCtx);
static void       s_osDelayMs(void *pCtx, uint32_t ms);
static void
s_osDelayUntilMs(void *pCtx, uint32_t *pLastWakeMs, uint32_t periodMs);
static void            s_osEnterCritical(void *pCtx);
static void            s_osExitCritical(void *pCtx);
static vmxDeckOsSem_t *s_osSemCreateBinary(void *pCtx);
static bool s_osSemTake(void *pCtx, vmxDeckOsSem_t *pSem, uint32_t timeoutMs);
static void s_osSemGive(void *pCtx, vmxDeckOsSem_t *pSem);
static void s_osSemGiveFromIsr(void *pCtx, vmxDeckOsSem_t *pSem);
static vmxDeckOsMutex_t *s_osMutexCreate(void *pCtx);
static bool
s_osMutexLock(void *pCtx, vmxDeckOsMutex_t *pMutex, uint32_t timeoutMs);
static void s_osMutexUnlock(void *pCtx, vmxDeckOsMutex_t *pMutex);
static vmxDeckOsQueue_t *
s_osQueueCreate(void *pCtx, size_t capacity, size_t itemSize);
static bool s_osQueueSend(
    void             *pCtx,
    vmxDeckOsQueue_t *pQueue,
    const void       *pItem,
    uint32_t          timeoutMs
);
static bool s_osQueueReceive(
    void             *pCtx,
    vmxDeckOsQueue_t *pQueue,
    void             *pItemOut,
    uint32_t          timeoutMs
);
static vmxDeckOsTask_t *s_osTaskCreate(
    void             *pCtx,
    vmxDeckOsTaskFn_t entry,
    const char       *pName,
    uint32_t          stackWords,
    void             *pArg,
    uint32_t          priority
);
static vmxDeckOsTask_t *s_osTaskCurrent(void *pCtx);
static uint32_t         s_osTaskNotifyTake(void *pCtx, uint32_t timeoutMs);
static void             s_osTaskNotifyGive(void *pCtx, vmxDeckOsTask_t *pTask);
static void     s_osTaskNotifyGiveFromIsr(void *pCtx, vmxDeckOsTask_t *pTask);
static void     s_osGetHeapStats(void *pCtx, vmxDeckOsHeapStats_t *pOutStats);
static uint16_t s_osGetTaskStackHwm(void *pCtx, vmxDeckOsTask_t *pTask);

/* ==== Static Constants ==================================================== */

static const vmxDeckOsOps_t freeRtosOsOps = {
    .isSchedulerRunning    = s_osIsSchedulerRunning,
    .startScheduler        = s_osStartScheduler,
    .nowMs                 = s_osNowMs,
    .delayMs               = s_osDelayMs,
    .delayUntilMs          = s_osDelayUntilMs,
    .enterCritical         = s_osEnterCritical,
    .exitCritical          = s_osExitCritical,
    .semCreateBinary       = s_osSemCreateBinary,
    .semTake               = s_osSemTake,
    .semGive               = s_osSemGive,
    .semGiveFromIsr        = s_osSemGiveFromIsr,
    .mutexCreate           = s_osMutexCreate,
    .mutexLock             = s_osMutexLock,
    .mutexUnlock           = s_osMutexUnlock,
    .queueCreate           = s_osQueueCreate,
    .queueSend             = s_osQueueSend,
    .queueReceive          = s_osQueueReceive,
    .taskCreate            = s_osTaskCreate,
    .taskCurrent           = s_osTaskCurrent,
    .taskNotifyTake        = s_osTaskNotifyTake,
    .taskNotifyGive        = s_osTaskNotifyGive,
    .taskNotifyGiveFromIsr = s_osTaskNotifyGiveFromIsr,
    .getHeapStats          = s_osGetHeapStats,
    .getTaskStackHwm       = s_osGetTaskStackHwm,
};

/* ==== Static Variables ==================================================== */

static vmxDeckOsConfig_t s_osConfig = {0};

/* ==== Public Function Implementations ===================================== */

vmxDeckOs_t
vmxDeckOsCreate
(
    const vmxDeckOsConfig_t *pCfg
)
{
    if (pCfg != NULL)
    {
        s_osConfig = *pCfg;
    }
    else
    {
        s_osConfig = (vmxDeckOsConfig_t){0};
    }

    vmxDeckOs_t os = {.pOps = &freeRtosOsOps, .pCtx = &s_osConfig};
    return os;
}

// NOLINTBEGIN(readability-identifier-naming)

void
vApplicationStackOverflowHook
(
    TaskHandle_t pTask,
    char        *pTaskName
)
{
    (void)pTask;
    char msg[96];
    (void)snprintf(
        msg, sizeof(msg), "\r\n[VMX Deck][FATAL] Stack overflow in task: %s",
        (pTaskName != NULL) ? pTaskName : "?"
    );
    s_reportFatal(msg);
}

void
vApplicationMallocFailedHook
(
    void
)
{
    s_reportFatal("\r\n[VMX Deck][FATAL] FreeRTOS heap allocation failed");
}

// NOLINTEND(readability-identifier-naming)

/* ==== Static Function Implementations ===================================== */

static void
s_reportFatal
(
    const char *pReason
)
{
    if (s_osConfig.onFatal != NULL)
    {
        s_osConfig.onFatal(s_osConfig.pFatalCtx, pReason);
    }
    taskDISABLE_INTERRUPTS();
    for (;;)
    {
    }
}

static TickType_t
s_toTicks
(
    uint32_t timeoutMs
)
{
    if (timeoutMs == VMXDECK_OS_WAIT_FOREVER)
    {
        return portMAX_DELAY;
    }
    return pdMS_TO_TICKS(timeoutMs);
}

static bool
s_osIsSchedulerRunning
(
    void *pCtx
)
{
    (void)pCtx;
    return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

static void
s_osStartScheduler
(
    void *pCtx
)
{
    (void)pCtx;
    vTaskStartScheduler();
}

static uint32_t
s_osNowMs
(
    void *pCtx
)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    }

    const vmxDeckOsConfig_t *pCfg = (const vmxDeckOsConfig_t *)pCtx;
    if (pCfg != NULL && pCfg->preSchedNowMs != NULL)
    {
        return pCfg->preSchedNowMs();
    }
    return 0U;
}

static void
s_osDelayMs
(
    void    *pCtx,
    uint32_t ms
)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskDelay(pdMS_TO_TICKS(ms));
        return;
    }

    const vmxDeckOsConfig_t *pCfg = (const vmxDeckOsConfig_t *)pCtx;
    if (pCfg != NULL && pCfg->preSchedDelayMs != NULL)
    {
        pCfg->preSchedDelayMs(ms);
    }
}

static void
s_osDelayUntilMs
(
    void     *pCtx,
    uint32_t *pLastWakeMs,
    uint32_t  periodMs
)
{
    (void)pCtx;
    TickType_t wake = pdMS_TO_TICKS(*pLastWakeMs);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(periodMs));
    *pLastWakeMs = (uint32_t)(wake * portTICK_PERIOD_MS);
}

static void
s_osEnterCritical
(
    void *pCtx
)
{
    (void)pCtx;
    taskENTER_CRITICAL();
}

static void
s_osExitCritical
(
    void *pCtx
)
{
    (void)pCtx;
    taskEXIT_CRITICAL();
}

static vmxDeckOsSem_t *
s_osSemCreateBinary
(
    void *pCtx
)
{
    (void)pCtx;
    return (vmxDeckOsSem_t *)xSemaphoreCreateBinary();
}

static bool
s_osSemTake
(
    void           *pCtx,
    vmxDeckOsSem_t *pSem,
    uint32_t        timeoutMs
)
{
    (void)pCtx;
    if (pSem == NULL)
    {
        return false;
    }
    return xSemaphoreTake((SemaphoreHandle_t)pSem, s_toTicks(timeoutMs)) ==
           pdTRUE;
}

static void
s_osSemGive
(
    void           *pCtx,
    vmxDeckOsSem_t *pSem
)
{
    (void)pCtx;
    if (pSem != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)pSem);
    }
}

static void
s_osSemGiveFromIsr
(
    void           *pCtx,
    vmxDeckOsSem_t *pSem
)
{
    (void)pCtx;
    if (pSem != NULL)
    {
        BaseType_t woken = pdFALSE;
        (void)xSemaphoreGiveFromISR((SemaphoreHandle_t)pSem, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static vmxDeckOsMutex_t *
s_osMutexCreate
(
    void *pCtx
)
{
    (void)pCtx;
    return (vmxDeckOsMutex_t *)xSemaphoreCreateMutex();
}

static bool
s_osMutexLock
(
    void             *pCtx,
    vmxDeckOsMutex_t *pMutex,
    uint32_t          timeoutMs
)
{
    (void)pCtx;
    if (pMutex == NULL)
    {
        return true;
    }
    return xSemaphoreTake((SemaphoreHandle_t)pMutex, s_toTicks(timeoutMs)) ==
           pdTRUE;
}

static void
s_osMutexUnlock
(
    void             *pCtx,
    vmxDeckOsMutex_t *pMutex
)
{
    (void)pCtx;
    if (pMutex != NULL)
    {
        (void)xSemaphoreGive((SemaphoreHandle_t)pMutex);
    }
}

static vmxDeckOsQueue_t *
s_osQueueCreate
(
    void  *pCtx,
    size_t capacity,
    size_t itemSize
)
{
    (void)pCtx;
    return (vmxDeckOsQueue_t *)xQueueCreate(
        (UBaseType_t)capacity, (UBaseType_t)itemSize
    );
}

static bool
s_osQueueSend
(
    void             *pCtx,
    vmxDeckOsQueue_t *pQueue,
    const void       *pItem,
    uint32_t          timeoutMs
)
{
    (void)pCtx;
    if (pQueue == NULL || pItem == NULL)
    {
        return false;
    }
    return xQueueSend((QueueHandle_t)pQueue, pItem, s_toTicks(timeoutMs)) ==
           pdPASS;
}

static bool
s_osQueueReceive
(
    void             *pCtx,
    vmxDeckOsQueue_t *pQueue,
    void             *pItemOut,
    uint32_t          timeoutMs
)
{
    (void)pCtx;
    if (pQueue == NULL || pItemOut == NULL)
    {
        return false;
    }
    return xQueueReceive(
               (QueueHandle_t)pQueue, pItemOut, s_toTicks(timeoutMs)
           ) == pdPASS;
}

static vmxDeckOsTask_t *
s_osTaskCreate
(
    void             *pCtx,
    vmxDeckOsTaskFn_t entry,
    const char       *pName,
    uint32_t          stackWords,
    void             *pArg,
    uint32_t          priority
)
{
    (void)pCtx;
    TaskHandle_t pHandle = NULL;
    if (xTaskCreate(
            entry, pName, (configSTACK_DEPTH_TYPE)stackWords, pArg,
            (UBaseType_t)(tskIDLE_PRIORITY + priority), &pHandle
        ) != pdPASS)
    {
        return NULL;
    }
    return (vmxDeckOsTask_t *)pHandle;
}

static vmxDeckOsTask_t *
s_osTaskCurrent
(
    void *pCtx
)
{
    (void)pCtx;
    return (vmxDeckOsTask_t *)xTaskGetCurrentTaskHandle();
}

static uint32_t
s_osTaskNotifyTake
(
    void    *pCtx,
    uint32_t timeoutMs
)
{
    (void)pCtx;
    return (uint32_t)ulTaskNotifyTake(pdTRUE, s_toTicks(timeoutMs));
}

static void
s_osTaskNotifyGive
(
    void            *pCtx,
    vmxDeckOsTask_t *pTask
)
{
    (void)pCtx;
    if (pTask != NULL)
    {
        (void)xTaskNotifyGive((TaskHandle_t)pTask);
    }
}

static void
s_osTaskNotifyGiveFromIsr
(
    void            *pCtx,
    vmxDeckOsTask_t *pTask
)
{
    (void)pCtx;
    if (pTask != NULL)
    {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR((TaskHandle_t)pTask, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static void
s_osGetHeapStats
(
    void                 *pCtx,
    vmxDeckOsHeapStats_t *pOutStats
)
{
    (void)pCtx;
    if (pOutStats != NULL)
    {
        pOutStats->freeBytes = (uint32_t)xPortGetFreeHeapSize();
        pOutStats->minEverFreeBytes =
            (uint32_t)xPortGetMinimumEverFreeHeapSize();
    }
}

static uint16_t
s_osGetTaskStackHwm
(
    void            *pCtx,
    vmxDeckOsTask_t *pTask
)
{
    (void)pCtx;
    return (uint16_t)uxTaskGetStackHighWaterMark((TaskHandle_t)pTask);
}
