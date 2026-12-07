/**
 * @file led.c
 * @brief Portable digital status LED driver implementation (zero global state).
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/drivers/led.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <string.h>

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

bool vsoLedInit(vsoLedDev_t *pDev, const vsoLedConfig_t *pCfg)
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
        if (!vsoHalGpioCreate(&pDev->gpio, pCfg->pGpioCfg))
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
    vsoLedSet(pDev, pCfg->bInitialOn);
    return true;
}

void vsoLedSet(vsoLedDev_t *pDev, bool bOn)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    pDev->bOn     = bOn;
    bool bPinHigh = (bOn != pDev->bActiveLow);
    vsoHalGpioWrite(&pDev->gpio.iface, bPinHigh);
}

bool vsoLedGet(const vsoLedDev_t *pDev)
{
    return (pDev != NULL) && pDev->bOn;
}
