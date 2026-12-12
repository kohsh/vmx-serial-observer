/**
 * @file led.c
 * @brief Portable digital status LED driver implementation (zero global state).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/drivers/led.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckLedInit
(
    vmxDeckLedDev_t          *pDev,
    const vmxDeckLedConfig_t *pCfg
)
{
    if (pDev == NULL || pCfg == NULL)
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->gpio.pOps != NULL)
    {
        pDev->gpio.iface = pCfg->gpio;
    }
    else if (pCfg->pGpioCfg != NULL)
    {
        if (!vmxDeckHalGpioCreate(&pDev->gpio, pCfg->pGpioCfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    pDev->bActiveLow   = pCfg->bActiveLow;
    pDev->bInitialized = true;
    vmxDeckLedSet(pDev, pCfg->bInitialOn);
    return true;
}

void
vmxDeckLedSet
(
    vmxDeckLedDev_t *pDev,
    bool             bOn
)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    pDev->bOn     = bOn;
    bool bPinHigh = (bOn != pDev->bActiveLow);
    vmxDeckHalGpioWrite(&pDev->gpio.iface, bPinHigh);
}

bool
vmxDeckLedGet
(
    const vmxDeckLedDev_t *pDev
)
{
    return (pDev != NULL) && pDev->bOn;
}
