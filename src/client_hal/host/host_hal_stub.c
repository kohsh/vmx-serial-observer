/**
 * @file host_hal_stub.c
 * @brief Host-build stub definitions for `vmxdeck::client_hal` factory and IRQ
 *        dispatch symbols.
 *
 * Allows standalone driver libraries (`vmxdeck::driver_*`) to own `vmxDeckHal*Obj_t`
 * instances and reference `vmxDeckHal*Create()` / `vmxDeckHal*IrqHandler()` while
 * linking cleanly into host unit tests (where tests inject fake `vmxDeckHal*_t`
 * vtables).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_hal/gpio.h>
#include <vmxdeck/client_hal/pwm.h>
#include <vmxdeck/client_hal/quad_timer.h>
#include <vmxdeck/client_hal/spi.h>
#include <vmxdeck/client_hal/uart.h>
#include <vmxdeck/client_hal/usb_pcd.h>

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckHalGpioCreate
(
    vmxDeckHalGpioObj_t          *pObj,
    const vmxDeckHalGpioConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
vmxDeckHalGpioConfigureAf
(
    const vmxDeckGpioAfPin_t *pAf
)
{
    (void)pAf;
    return false;
}

bool
vmxDeckHalPwmCreate
(
    vmxDeckHalPwmObj_t          *pObj,
    const vmxDeckHalPwmConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
vmxDeckHalQuadTimerCreate
(
    vmxDeckHalQuadTimerObj_t          *pObj,
    const vmxDeckHalQuadTimerConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
vmxDeckHalSpiCreate
(
    vmxDeckHalSpiObj_t          *pObj,
    const vmxDeckHalSpiConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
vmxDeckHalSpiDmaTxIrqHandler
(
    vmxDeckHalSpiObj_t *pObj
)
{
    (void)pObj;
}

void
vmxDeckHalSpiIrqHandler
(
    vmxDeckHalSpiObj_t *pObj
)
{
    (void)pObj;
}

bool
vmxDeckHalUartCreate
(
    vmxDeckHalUartObj_t          *pObj,
    const vmxDeckHalUartConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
vmxDeckHalUartIrqHandler
(
    vmxDeckHalUartObj_t *pObj
)
{
    (void)pObj;
}

bool
vmxDeckHalUsbPcdCreate
(
    vmxDeckHalUsbPcdObj_t          *pObj,
    const vmxDeckHalUsbPcdConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
vmxDeckHalUsbPcdIrqHandler
(
    vmxDeckHalUsbPcdObj_t *pObj
)
{
    (void)pObj;
}
