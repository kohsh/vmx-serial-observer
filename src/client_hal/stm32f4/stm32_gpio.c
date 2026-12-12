/**
 * @file stm32_gpio.c
 * @brief STM32F4 GPIO pin HAL adapter implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_hal/gpio.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Gpio
{
    GPIO_TypeDef *pPort;
    uint16_t      pin;
} stm32Gpio_t;

_Static_assert(
    sizeof(stm32Gpio_t) <= VMXDECK_HAL_GPIO_STORAGE_SIZE,
    "VMXDECK_HAL_GPIO_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Gpio_t) <= 8U,
    "stm32Gpio_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(vmxDeckHalGpioObj_t, storage) % 8U) == 0U,
    "vmxDeckHalGpioObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static GPIO_TypeDef *s_mapGpioPort(vmxDeckGpioPort_t port);
static uint16_t      s_mapGpioPin(uint8_t pin);
static uint32_t      s_mapGpioMode(vmxDeckGpioMode_t mode);
static uint32_t      s_mapGpioPull(vmxDeckGpioPull_t pull);
static uint32_t      s_mapGpioSpeed(vmxDeckGpioSpeed_t speed);
static void          s_enableGpioClk(vmxDeckGpioPort_t port);
static bool          s_gpioRead(void *pCtx);
static void          s_gpioWrite(void *pCtx, bool bHigh);

/* ==== Static Constants ==================================================== */

static const vmxDeckHalGpioOps_t stm32GpioOps = {
    .read  = s_gpioRead,
    .write = s_gpioWrite,
};

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckHalGpioCreate
(
    vmxDeckHalGpioObj_t          *pObj,
    const vmxDeckHalGpioConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    GPIO_TypeDef *pPort = s_mapGpioPort(pCfg->port);
    uint16_t      pin   = s_mapGpioPin(pCfg->pin);
    if (pPort == NULL || pin == 0U)
    {
        return false;
    }

    stm32Gpio_t *pHw = (stm32Gpio_t *)(void *)pObj->storage;
    pHw->pPort       = pPort;
    pHw->pin         = pin;

    s_enableGpioClk(pCfg->port);

    if (pCfg->mode == VMXDECK_GPIO_MODE_OUTPUT_PP ||
        pCfg->mode == VMXDECK_GPIO_MODE_OUTPUT_OD)
    {
        HAL_GPIO_WritePin(
            pPort, pin, pCfg->bInitialHigh ? GPIO_PIN_SET : GPIO_PIN_RESET
        );
    }

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin              = pin;
    gpio.Mode             = s_mapGpioMode(pCfg->mode);
    gpio.Pull             = s_mapGpioPull(pCfg->pull);
    gpio.Speed            = s_mapGpioSpeed(pCfg->speed);
    HAL_GPIO_Init(pPort, &gpio);

    pObj->iface.pOps = &stm32GpioOps;
    pObj->iface.pCtx = pHw;
    return true;
}

bool
vmxDeckHalGpioConfigureAf
(
    const vmxDeckGpioAfPin_t *pAf
)
{
    if (pAf == NULL)
    {
        return false;
    }

    GPIO_TypeDef *pPort = s_mapGpioPort(pAf->port);
    uint16_t      pin   = s_mapGpioPin(pAf->pin);
    if (pPort == NULL || pin == 0U)
    {
        return false;
    }

    s_enableGpioClk(pAf->port);

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin              = pin;
    gpio.Mode             = GPIO_MODE_AF_PP;
    gpio.Pull             = s_mapGpioPull(pAf->pull);
    gpio.Speed            = s_mapGpioSpeed(pAf->speed);
    gpio.Alternate        = (uint32_t)pAf->alternate;
    HAL_GPIO_Init(pPort, &gpio);
    return true;
}

/* ==== Static Function Implementations ===================================== */

static GPIO_TypeDef *
s_mapGpioPort
(
    vmxDeckGpioPort_t port
)
{
    switch (port)
    {
        case VMXDECK_GPIO_PORT_A: return GPIOA;
        case VMXDECK_GPIO_PORT_B: return GPIOB;
        case VMXDECK_GPIO_PORT_C: return GPIOC;
        case VMXDECK_GPIO_PORT_D: return GPIOD;
        case VMXDECK_GPIO_PORT_E: return GPIOE;
        case VMXDECK_GPIO_PORT_H: return GPIOH;
        default: return NULL;
    }
}

static uint16_t
s_mapGpioPin
(
    uint8_t pin
)
{
    return (pin < 16U) ? (uint16_t)(1U << pin) : 0U;
}

static uint32_t
s_mapGpioMode
(
    vmxDeckGpioMode_t mode
)
{
    switch (mode)
    {
        case VMXDECK_GPIO_MODE_INPUT: return GPIO_MODE_INPUT;
        case VMXDECK_GPIO_MODE_OUTPUT_PP: return GPIO_MODE_OUTPUT_PP;
        case VMXDECK_GPIO_MODE_OUTPUT_OD: return GPIO_MODE_OUTPUT_OD;
        default: return GPIO_MODE_INPUT;
    }
}

static uint32_t
s_mapGpioPull
(
    vmxDeckGpioPull_t pull
)
{
    switch (pull)
    {
        case VMXDECK_GPIO_PULL_NONE: return GPIO_NOPULL;
        case VMXDECK_GPIO_PULL_UP: return GPIO_PULLUP;
        case VMXDECK_GPIO_PULL_DOWN: return GPIO_PULLDOWN;
        default: return GPIO_NOPULL;
    }
}

static uint32_t
s_mapGpioSpeed
(
    vmxDeckGpioSpeed_t speed
)
{
    switch (speed)
    {
        case VMXDECK_GPIO_SPEED_LOW: return GPIO_SPEED_FREQ_LOW;
        case VMXDECK_GPIO_SPEED_MEDIUM: return GPIO_SPEED_FREQ_MEDIUM;
        case VMXDECK_GPIO_SPEED_HIGH: return GPIO_SPEED_FREQ_HIGH;
        case VMXDECK_GPIO_SPEED_VERY_HIGH: return GPIO_SPEED_FREQ_VERY_HIGH;
        default: return GPIO_SPEED_FREQ_LOW;
    }
}

static void
s_enableGpioClk
(
    vmxDeckGpioPort_t port
)
{
    switch (port)
    {
        case VMXDECK_GPIO_PORT_A: __HAL_RCC_GPIOA_CLK_ENABLE(); break;
        case VMXDECK_GPIO_PORT_B: __HAL_RCC_GPIOB_CLK_ENABLE(); break;
        case VMXDECK_GPIO_PORT_C: __HAL_RCC_GPIOC_CLK_ENABLE(); break;
        case VMXDECK_GPIO_PORT_D: __HAL_RCC_GPIOD_CLK_ENABLE(); break;
        case VMXDECK_GPIO_PORT_E: __HAL_RCC_GPIOE_CLK_ENABLE(); break;
        case VMXDECK_GPIO_PORT_H: __HAL_RCC_GPIOH_CLK_ENABLE(); break;
        default: break;
    }
}

static bool
s_gpioRead
(
    void *pCtx
)
{
    const stm32Gpio_t *pHw = (const stm32Gpio_t *)pCtx;
    if (pHw == NULL || pHw->pPort == NULL)
    {
        return false;
    }
    return HAL_GPIO_ReadPin(pHw->pPort, pHw->pin) == GPIO_PIN_SET;
}

static void
s_gpioWrite
(
    void *pCtx,
    bool  bHigh
)
{
    const stm32Gpio_t *pHw = (const stm32Gpio_t *)pCtx;
    if (pHw == NULL || pHw->pPort == NULL)
    {
        return;
    }
    HAL_GPIO_WritePin(
        pHw->pPort, pHw->pin, bHigh ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
}
