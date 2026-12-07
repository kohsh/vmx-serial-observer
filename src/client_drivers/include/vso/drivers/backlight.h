/**
 * @file backlight.h
 * @brief Portable PWM backlight driver decoupled from hardware timers via
 *        @ref vso_client_hal.
 *
 * @defgroup vso_client_drivers Portable Client Peripheral Drivers
 * @brief Standalone, host-testable C11 device drivers with zero global state.
 *        Every driver operates strictly on an instance object (`vso*Dev_t`)
 *        passed by pointer and interacts with hardware via @ref vso_client_hal
 *        and OS primitives via @ref vso_client_os.
 * @{
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/client_hal/pwm.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

/** @brief Static configuration passed to `vsoBacklightInit()`. */
typedef struct vsoBacklightConfig
{
    /** @brief Hardware PWM config (used when `pwm.pOps == NULL`). */
    const vsoHalPwmConfig_t *pPwmCfg;
    /** @brief Optional pre-bound PWM interface (for host mocks). */
    vsoHalPwm_t pwm;
    /** @brief Timer compare value corresponding to 100% brightness. */
    uint32_t maxCompare;
    /** @brief Initial brightness percentage [0..100]. */
    uint8_t initialPct;
    /** @brief True if 0 compare = full brightness (inverted PWM). */
    bool bActiveLow;
} vsoBacklightConfig_t;

/** @brief Per-instance backlight device owning its PWM HAL object. */
typedef struct vsoBacklightDev
{
    /** @brief Owned PWM HAL object. */
    vsoHalPwmObj_t pwm;
    /** @brief Compare value at 100% duty. */
    uint32_t maxCompare;
    /** @brief Last applied brightness percentage [0..100]. */
    uint8_t currentPct;
    /** @brief Polarity inversion flag. */
    bool bActiveLow;
    /** @brief True once `vsoBacklightInit()` succeeds. */
    bool bInitialized;
} vsoBacklightDev_t;

/* ========================================================================== */
/* Public Function Declarations                                               */
/* ========================================================================== */

/**
 * @brief Initializes a backlight device instance, sets initial duty, and starts
 *        PWM.
 * @param pDev Backlight device instance pointer.
 * @param pCfg Configuration binding PWM HAL handle, scale, polarity, and
 *             initial brightness.
 * @return true on success.
 */
bool vsoBacklightInit(vsoBacklightDev_t          *pDev,
                      const vsoBacklightConfig_t *pCfg);

/**
 * @brief Sets LCD backlight brightness percentage [0..100] (values > 100 clamp
 *        to 100).
 * @param pDev    Backlight device instance pointer.
 * @param percent Desired brightness percentage.
 */
void vsoBacklightSet(vsoBacklightDev_t *pDev, uint8_t percent);

/**
 * @brief Returns the last applied brightness percentage [0..100].
 * @param pDev Backlight device instance pointer.
 * @return Current brightness percentage, or 0 if @p pDev is NULL.
 */
uint8_t vsoBacklightGet(const vsoBacklightDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
