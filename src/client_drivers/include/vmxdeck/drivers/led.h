/**
 * @file led.h
 * @brief Portable digital status LED driver owning its GPIO HAL resource.
 *
 * @addtogroup vmxdeck_client_drivers
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Configuration passed to `vmxDeckLedInit()`. */
typedef struct vmxDeckLedConfig
{
    /** @brief Hardware GPIO config (used when `gpio.pOps == NULL`). */
    const vmxDeckHalGpioConfig_t *pGpioCfg;
    /** @brief Optional pre-bound GPIO interface (for host mocks). */
    vmxDeckHalGpio_t gpio;
    /** @brief True if logic LOW illuminates the LED. */
    bool bActiveLow;
    /** @brief Initial logical LED state. */
    bool bInitialOn;
} vmxDeckLedConfig_t;

/** @brief Per-instance status LED device owning its GPIO HAL object. */
typedef struct vmxDeckLedDev
{
    /** @brief Owned GPIO HAL object. */
    vmxDeckHalGpioObj_t gpio;
    /** @brief Polarity inversion flag. */
    bool bActiveLow;
    /** @brief Current logical LED state. */
    bool bOn;
    /** @brief True once `vmxDeckLedInit()` succeeds. */
    bool bInitialized;
} vmxDeckLedDev_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Initializes an LED device and its owned GPIO HAL resource. */
bool vmxDeckLedInit(vmxDeckLedDev_t *pDev, const vmxDeckLedConfig_t *pCfg);

/** @brief Drives the LED logically on or off (respecting `bActiveLow`). */
void vmxDeckLedSet(vmxDeckLedDev_t *pDev, bool bOn);

/** @brief Returns the last applied logical LED state. */
bool vmxDeckLedGet(const vmxDeckLedDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_drivers */
