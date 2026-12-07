/**
 * @file encoder.c
 * @brief Portable quadrature encoder + pushbutton debouncer (zero globals).
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/drivers/encoder.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <string.h>

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

static int16_t s_sampleDetents(vsoEncoderDev_t *pDev);
static void s_pollButton(vsoEncoderDev_t *pDev, bool bRawPressed, uint32_t dtMs,
                         vsoEncoderEvent_t *pOutEvents, size_t *pOutCount,
                         size_t maxEvents);

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

bool vsoEncoderInit(vsoEncoderDev_t *pDev, const vsoEncoderConfig_t *pCfg)
{
    if (pDev == NULL || pCfg == NULL)
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->timer.pOps != NULL)
    {
        pDev->timer.iface = pCfg->timer;
    }
    else if (pCfg->pTimerCfg != NULL)
    {
        if (!vsoHalQuadTimerCreate(&pDev->timer, pCfg->pTimerCfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    if (pCfg->button.pOps != NULL)
    {
        pDev->button.iface = pCfg->button;
    }
    else if (pCfg->pButtonCfg != NULL)
    {
        if (!vsoHalGpioCreate(&pDev->button, pCfg->pButtonCfg))
        {
            return false;
        }
    }

    pDev->countsPerDetent = (pCfg->countsPerDetent > 0)
                                ? pCfg->countsPerDetent
                                : VSO_ENC_DEFAULT_COUNTS_PER_DETENT;
    pDev->debounceMs  = (pCfg->debounceMs > 0U) ? pCfg->debounceMs
                                                : VSO_BTN_DEFAULT_DEBOUNCE_MS;
    pDev->longPressMs = (pCfg->longPressMs > 0U)
                            ? pCfg->longPressMs
                            : VSO_BTN_DEFAULT_LONG_PRESS_MS;
    pDev->bButtonActiveLow = pCfg->bButtonActiveLow;
    pDev->bEnableLongPress = pCfg->bEnableLongPress;

    vsoHalQuadTimerSetCount(&pDev->timer.iface, 0U);
    if (!vsoHalQuadTimerStart(&pDev->timer.iface))
    {
        return false;
    }

    pDev->lastCnt      = vsoHalQuadTimerGetCount(&pDev->timer.iface);
    pDev->bInitialized = true;
    return true;
}

size_t vsoEncoderPoll(vsoEncoderDev_t *pDev, uint32_t dtMs,
                      vsoEncoderEvent_t *pOutEvents, size_t maxEvents)
{
    if (pDev == NULL || !pDev->bInitialized || pOutEvents == NULL ||
        maxEvents == 0U)
    {
        return 0U;
    }

    size_t  count   = 0U;
    int16_t detents = s_sampleDetents(pDev);
    if (detents != 0 && count < maxEvents)
    {
        pOutEvents[count].kind  = VSO_ENCODER_EVENT_ROTATE;
        pOutEvents[count].delta = detents;
        count++;
    }

    if (pDev->button.iface.pOps != NULL)
    {
        bool bPinHigh    = vsoHalGpioRead(&pDev->button.iface);
        bool bRawPressed = (bPinHigh != pDev->bButtonActiveLow);
        s_pollButton(pDev, bRawPressed, dtMs, pOutEvents, &count, maxEvents);
    }

    return count;
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

static int16_t s_sampleDetents(vsoEncoderDev_t *pDev)
{
    uint16_t now    = vsoHalQuadTimerGetCount(&pDev->timer.iface);
    int16_t  delta  = (int16_t)(now - pDev->lastCnt);
    pDev->lastCnt   = now;
    pDev->accum    += (int32_t)delta;

    int16_t detents  = (int16_t)(pDev->accum / pDev->countsPerDetent);
    pDev->accum     -= (int32_t)detents * pDev->countsPerDetent;
    return detents;
}

static void s_pollButton(vsoEncoderDev_t *pDev, bool bRawPressed, uint32_t dtMs,
                         vsoEncoderEvent_t *pOutEvents, size_t *pOutCount,
                         size_t maxEvents)
{
    if (bRawPressed != pDev->bRawPrev)
    {
        pDev->bRawPrev          = bRawPressed;
        pDev->debounceElapsedMs = 0U;
    }
    else if (pDev->debounceElapsedMs < pDev->debounceMs)
    {
        pDev->debounceElapsedMs += dtMs;
    }

    if (pDev->debounceElapsedMs >= pDev->debounceMs &&
        bRawPressed != pDev->bStablePressed)
    {
        pDev->bStablePressed = bRawPressed;
        if (bRawPressed)
        {
            pDev->holdMs     = 0U;
            pDev->bLongFired = false;
        }
        else
        {
            /* Emit short-press on release if long-press did not fire. */
            if (!pDev->bLongFired && *pOutCount < maxEvents)
            {
                pOutEvents[*pOutCount].kind  = VSO_ENCODER_EVENT_SHORT_PRESS;
                pOutEvents[*pOutCount].delta = 0;
                (*pOutCount)++;
            }
            pDev->holdMs     = 0U;
            pDev->bLongFired = false;
        }
    }

    if (pDev->bStablePressed && !pDev->bLongFired && pDev->bEnableLongPress)
    {
        pDev->holdMs += dtMs;
        if (pDev->holdMs >= pDev->longPressMs)
        {
            pDev->bLongFired = true;
            if (*pOutCount < maxEvents)
            {
                pOutEvents[*pOutCount].kind  = VSO_ENCODER_EVENT_LONG_PRESS;
                pOutEvents[*pOutCount].delta = 0;
                (*pOutCount)++;
            }
        }
    }
}
