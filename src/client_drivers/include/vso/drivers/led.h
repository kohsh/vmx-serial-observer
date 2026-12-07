/**
 * @file led.h
 * @brief Portable digital status LED driver owning its GPIO HAL resource.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/client_hal/gpio.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

/** @brief Configuration passed to `vsoLedInit()`. */
typedef struct vsoLedConfig
{
    /** @brief Hardware GPIO config (used when `gpio.pOps == NULL`). */
    const vsoHalGpioConfig_t *pGpioCfg;
    /** @brief Optional pre-bound GPIO interface (for host mocks). */
    vsoHalGpio_t gpio;
    /** @brief True if logic LOW illuminates the LED. */
    bool bActiveLow;
    /** @brief Initial logical LED state. */
    bool bInitialOn;
} vsoLedConfig_t;

/** @brief Per-instance status LED device owning its GPIO HAL object. */
typedef struct vsoLedDev
{
    /** @brief Owned GPIO HAL object. */
    vsoHalGpioObj_t gpio;
    /** @brief Polarity inversion flag. */
    bool bActiveLow;
    /** @brief Current logical LED state. */
    bool bOn;
    /** @brief True once `vsoLedInit()` succeeds. */
    bool bInitialized;
} vsoLedDev_t;

/* ========================================================================== */
/* Public Function Declarations                                               */
/* ========================================================================== */

/** @brief Initializes an LED device and its owned GPIO HAL resource. */
bool vsoLedInit(vsoLedDev_t *pDev, const vsoLedConfig_t *pCfg);

/** @brief Drives the LED logically on or off (respecting `bActiveLow`). */
void vsoLedSet(vsoLedDev_t *pDev, bool bOn);

/** @brief Returns the last applied logical LED state. */
bool vsoLedGet(const vsoLedDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
