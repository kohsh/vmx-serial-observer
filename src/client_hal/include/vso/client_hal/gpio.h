/**
 * @file gpio.h
 * @brief Portable digital GPIO HAL interface and opaque factory declaration.
 *
 * @addtogroup vso_client_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform GPIO pin instance.
 */
#define VSO_HAL_GPIO_STORAGE_SIZE (16U)

/* ==== Types =============================================================== */

/** @brief Portable GPIO port identifiers. */
typedef enum vsoGpioPort
{
    VSO_GPIO_PORT_A = 0U,
    VSO_GPIO_PORT_B,
    VSO_GPIO_PORT_C,
    VSO_GPIO_PORT_D,
    VSO_GPIO_PORT_E,
    VSO_GPIO_PORT_H,
} vsoGpioPort_t;

/** @brief Portable GPIO direction / output driver modes. */
typedef enum vsoGpioMode
{
    VSO_GPIO_MODE_INPUT = 0U,
    VSO_GPIO_MODE_OUTPUT_PP,
    VSO_GPIO_MODE_OUTPUT_OD,
} vsoGpioMode_t;

/** @brief Portable GPIO internal pull resistor modes. */
typedef enum vsoGpioPull
{
    VSO_GPIO_PULL_NONE = 0U,
    VSO_GPIO_PULL_UP,
    VSO_GPIO_PULL_DOWN,
} vsoGpioPull_t;

/** @brief Portable GPIO slew-rate / output drive speed levels. */
typedef enum vsoGpioSpeed
{
    VSO_GPIO_SPEED_LOW = 0U,
    VSO_GPIO_SPEED_MEDIUM,
    VSO_GPIO_SPEED_HIGH,
    VSO_GPIO_SPEED_VERY_HIGH,
} vsoGpioSpeed_t;

/**
 * @brief Portable alternate-function pin descriptor
 *        (pin index `0..15`, AF index `0..15`).
 */
typedef struct vsoGpioAfPin
{
    vsoGpioPort_t  port;
    uint8_t        pin;
    vsoGpioPull_t  pull;
    vsoGpioSpeed_t speed;
    uint8_t        alternate;
} vsoGpioAfPin_t;

/** @brief Operations table for a single digital GPIO pin. */
typedef struct vsoHalGpioOps
{
    /** Returns true for logic HIGH, false for LOW. */
    bool (*read)(void *pCtx);
    /** Drives pin HIGH (true) or LOW (false). */
    void (*write)(void *pCtx, bool bHigh);
} vsoHalGpioOps_t;

/** @brief Bound digital GPIO pin interface (vtable + backend context). */
typedef struct vsoHalGpio
{
    /** Operations vtable. */
    const vsoHalGpioOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vsoHalGpio_t;

/**
 * @brief Caller-owned concrete GPIO HAL object
 *        (portable interface + opaque storage).
 */
typedef struct vsoHalGpioObj
{
    /** Bound polymorphic interface. */
    vsoHalGpio_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VSO_HAL_GPIO_STORAGE_SIZE];
} vsoHalGpioObj_t;

/** @brief Platform-neutral configuration for a digital GPIO pin. */
typedef struct vsoHalGpioConfig
{
    vsoGpioPort_t port;
    /** Pin number `0..15`. */
    uint8_t        pin;
    vsoGpioMode_t  mode;
    vsoGpioPull_t  pull;
    vsoGpioSpeed_t speed;
    /** Applied before enabling output mode. */
    bool bInitialHigh;
} vsoHalGpioConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VSO_HAL_BACKEND`.
 */
bool vsoHalGpioCreate(vsoHalGpioObj_t *pObj, const vsoHalGpioConfig_t *pCfg);

/**
 * @brief Configures a pin in push-pull alternate-function mode via
 *        `VSO_HAL_BACKEND`.
 */
bool vsoHalGpioConfigureAf(const vsoGpioAfPin_t *pAf);

/**
 * @brief Reads the current logic level of a bound GPIO pin (false if unbound).
 */
static inline bool
vsoHalGpioRead(
    const vsoHalGpio_t *pGpio
)
{
    if (pGpio != NULL && pGpio->pOps != NULL && pGpio->pOps->read != NULL)
    {
        return pGpio->pOps->read(pGpio->pCtx);
    }
    return false;
}

/** @brief Writes a logic level to a bound GPIO pin (no-op if unbound). */
static inline void
vsoHalGpioWrite(
    const vsoHalGpio_t *pGpio,
    bool                bHigh
)
{
    if (pGpio != NULL && pGpio->pOps != NULL && pGpio->pOps->write != NULL)
    {
        pGpio->pOps->write(pGpio->pCtx, bHigh);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_hal */
