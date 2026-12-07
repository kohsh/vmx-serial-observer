/**
 * @file backlight.c
 * @brief Portable PWM backlight driver implementation (zero global state).
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/drivers/backlight.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <string.h>

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

static uint32_t s_pctToCompare(const vsoBacklightDev_t *pDev, uint8_t pct);

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

bool vsoBacklightInit(vsoBacklightDev_t *pDev, const vsoBacklightConfig_t *pCfg)
{
    if (pDev == NULL || pCfg == NULL || pCfg->maxCompare == 0U)
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->pwm.pOps != NULL)
    {
        pDev->pwm.iface = pCfg->pwm;
    }
    else if (pCfg->pPwmCfg != NULL)
    {
        if (!vsoHalPwmCreate(&pDev->pwm, pCfg->pPwmCfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    pDev->maxCompare = pCfg->maxCompare;
    pDev->bActiveLow = pCfg->bActiveLow;

    uint8_t clamped  = (pCfg->initialPct > 100U) ? 100U : pCfg->initialPct;
    pDev->currentPct = clamped;
    vsoHalPwmSetCompare(&pDev->pwm.iface, s_pctToCompare(pDev, clamped));

    if (!vsoHalPwmStart(&pDev->pwm.iface))
    {
        return false;
    }

    pDev->bInitialized = true;
    return true;
}

void vsoBacklightSet(vsoBacklightDev_t *pDev, uint8_t percent)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    uint8_t clamped  = (percent > 100U) ? 100U : percent;
    pDev->currentPct = clamped;
    vsoHalPwmSetCompare(&pDev->pwm.iface, s_pctToCompare(pDev, clamped));
}

uint8_t vsoBacklightGet(const vsoBacklightDev_t *pDev)
{
    return (pDev != NULL) ? pDev->currentPct : 0U;
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

static uint32_t s_pctToCompare(const vsoBacklightDev_t *pDev, uint8_t pct)
{
    uint32_t clamped = (pct > 100U) ? 100U : (uint32_t)pct;
    uint32_t duty    = (clamped * pDev->maxCompare) / 100U;
    return pDev->bActiveLow ? (pDev->maxCompare - duty) : duty;
}
