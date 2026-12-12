/**
 * @file timebase.h
 * @brief Opaque-handle dedicated hardware timer tick timebase interface.
 *
 * @addtogroup vmxdeck_client_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Opaque byte storage size for one platform timebase HAL instance. */
#define VMXDECK_HAL_TIMEBASE_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/** @brief Caller-owned concrete timebase HAL object. */
typedef struct vmxDeckHalTimebaseObj
{
    /** Backend-private state. */
    alignas(8) uint8_t storage[VMXDECK_HAL_TIMEBASE_STORAGE_SIZE];
} vmxDeckHalTimebaseObj_t;

/** @brief Platform-neutral configuration for the dedicated HAL tick timer. */
typedef struct vmxDeckHalTimebaseConfig
{
    /** Hardware timer instance number (e.g. `11` for TIM11). */
    uint8_t timerId;
    /** Tick interrupt frequency in Hz (typically 1000). */
    uint32_t tickHz;
} vmxDeckHalTimebaseConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Binds the caller-owned timebase object and configuration before
 *        `vmxDeckHalSystemInit()` / `HAL_InitTick()`.
 * @param pObj Caller-owned opaque timebase storage (must remain valid for the
 *             lifetime of the firmware).
 * @param pCfg Timer selection and tick rate configuration (copied internally).
 */
void vmxDeckHalTimebaseBind(
    vmxDeckHalTimebaseObj_t          *pObj,
    const vmxDeckHalTimebaseConfig_t *pCfg
);

/** @brief Handles the hardware timer update interrupt for @p pObj. */
void vmxDeckHalTimebaseIrqHandler(vmxDeckHalTimebaseObj_t *pObj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_hal */
