/**
 * @file gpio.h
 * @brief Portable digital GPIO HAL interface and opaque factory declaration.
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
#define VMXDECK_HAL_GPIO_STORAGE_SIZE (16U)

/* ==== Types =============================================================== */

/** @brief Portable GPIO port identifiers. */
typedef enum vmxDeckGpioPort
{
    VMXDECK_GPIO_PORT_A = 0U,
    VMXDECK_GPIO_PORT_B,
    VMXDECK_GPIO_PORT_C,
    VMXDECK_GPIO_PORT_D,
    VMXDECK_GPIO_PORT_E,
    VMXDECK_GPIO_PORT_H,
} vmxDeckGpioPort_t;

/** @brief Portable GPIO direction / output driver modes. */
typedef enum vmxDeckGpioMode
{
    VMXDECK_GPIO_MODE_INPUT = 0U,
    VMXDECK_GPIO_MODE_OUTPUT_PP,
    VMXDECK_GPIO_MODE_OUTPUT_OD,
} vmxDeckGpioMode_t;

/** @brief Portable GPIO internal pull resistor modes. */
typedef enum vmxDeckGpioPull
{
    VMXDECK_GPIO_PULL_NONE = 0U,
    VMXDECK_GPIO_PULL_UP,
    VMXDECK_GPIO_PULL_DOWN,
} vmxDeckGpioPull_t;

/** @brief Portable GPIO slew-rate / output drive speed levels. */
typedef enum vmxDeckGpioSpeed
{
    VMXDECK_GPIO_SPEED_LOW = 0U,
    VMXDECK_GPIO_SPEED_MEDIUM,
    VMXDECK_GPIO_SPEED_HIGH,
    VMXDECK_GPIO_SPEED_VERY_HIGH,
} vmxDeckGpioSpeed_t;

/**
 * @brief Portable alternate-function pin descriptor
 *        (pin index `0..15`, AF index `0..15`).
 */
typedef struct vmxDeckGpioAfPin
{
    vmxDeckGpioPort_t  port;
    uint8_t            pin;
    vmxDeckGpioPull_t  pull;
    vmxDeckGpioSpeed_t speed;
    uint8_t            alternate;
} vmxDeckGpioAfPin_t;

/** @brief Operations table for a single digital GPIO pin. */
typedef struct vmxDeckHalGpioOps
{
    /** Returns true for logic HIGH, false for LOW. */
    bool (*read)(void *pCtx);
    /** Drives pin HIGH (true) or LOW (false). */
    void (*write)(void *pCtx, bool bHigh);
} vmxDeckHalGpioOps_t;

/** @brief Bound digital GPIO pin interface (vtable + backend context). */
typedef struct vmxDeckHalGpio
{
    /** Operations vtable. */
    const vmxDeckHalGpioOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} vmxDeckHalGpio_t;

/**
 * @brief Caller-owned concrete GPIO HAL object
 *        (portable interface + opaque storage).
 */
typedef struct vmxDeckHalGpioObj
{
    /** Bound polymorphic interface. */
    vmxDeckHalGpio_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[VMXDECK_HAL_GPIO_STORAGE_SIZE];
} vmxDeckHalGpioObj_t;

/** @brief Platform-neutral configuration for a digital GPIO pin. */
typedef struct vmxDeckHalGpioConfig
{
    vmxDeckGpioPort_t port;
    /** Pin number `0..15`. */
    uint8_t            pin;
    vmxDeckGpioMode_t  mode;
    vmxDeckGpioPull_t  pull;
    vmxDeckGpioSpeed_t speed;
    /** Applied before enabling output mode. */
    bool bInitialHigh;
} vmxDeckHalGpioConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `VMXDECK_HAL_BACKEND`.
 */
bool vmxDeckHalGpioCreate(
    vmxDeckHalGpioObj_t          *pObj,
    const vmxDeckHalGpioConfig_t *pCfg
);

/**
 * @brief Configures a pin in push-pull alternate-function mode via
 *        `VMXDECK_HAL_BACKEND`.
 */
bool vmxDeckHalGpioConfigureAf(const vmxDeckGpioAfPin_t *pAf);

/**
 * @brief Reads the current logic level of a bound GPIO pin (false if unbound).
 */
static inline bool
vmxDeckHalGpioRead(
    const vmxDeckHalGpio_t *pGpio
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
vmxDeckHalGpioWrite(
    const vmxDeckHalGpio_t *pGpio,
    bool                    bHigh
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

/** @} */ /* end of vmxdeck_client_hal */
