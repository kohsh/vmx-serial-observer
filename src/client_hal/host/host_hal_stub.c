/**
 * @file host_hal_stub.c
 * @brief Host-build stub definitions for `vso::client_hal` factory and IRQ
 *        dispatch symbols.
 *
 * Allows standalone driver libraries (`vso::driver_*`) to own `vsoHal*Obj_t`
 * instances and reference `vsoHal*Create()` / `vsoHal*IrqHandler()` while
 * linking cleanly into host unit tests (where tests inject fake `vsoHal*_t`
 * vtables).
 */

/* ==== Application Includes ================================================ */
#include <vso/client_hal/gpio.h>
#include <vso/client_hal/pwm.h>
#include <vso/client_hal/quad_timer.h>
#include <vso/client_hal/spi.h>
#include <vso/client_hal/uart.h>
#include <vso/client_hal/usb_pcd.h>

/* ==== Public Function Implementations ===================================== */

bool
vsoHalGpioCreate
(
    vsoHalGpioObj_t          *pObj,
    const vsoHalGpioConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
vsoHalGpioConfigureAf
(
    const vsoGpioAfPin_t *pAf
)
{
    (void)pAf;
    return false;
}

bool
vsoHalPwmCreate
(
    vsoHalPwmObj_t          *pObj,
    const vsoHalPwmConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
vsoHalQuadTimerCreate
(
    vsoHalQuadTimerObj_t          *pObj,
    const vsoHalQuadTimerConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
vsoHalSpiCreate
(
    vsoHalSpiObj_t          *pObj,
    const vsoHalSpiConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
vsoHalSpiDmaTxIrqHandler
(
    vsoHalSpiObj_t *pObj
)
{
    (void)pObj;
}

void
vsoHalSpiIrqHandler
(
    vsoHalSpiObj_t *pObj
)
{
    (void)pObj;
}

bool
vsoHalUartCreate
(
    vsoHalUartObj_t          *pObj,
    const vsoHalUartConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
vsoHalUartIrqHandler
(
    vsoHalUartObj_t *pObj
)
{
    (void)pObj;
}

bool
vsoHalUsbPcdCreate
(
    vsoHalUsbPcdObj_t          *pObj,
    const vsoHalUsbPcdConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
vsoHalUsbPcdIrqHandler
(
    vsoHalUsbPcdObj_t *pObj
)
{
    (void)pObj;
}
