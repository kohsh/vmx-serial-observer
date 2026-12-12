/**
 * @file stm32_uart.c
 * @brief STM32F4 USART HAL implementation (opaque handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_hal/uart.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Uart
{
    UART_HandleTypeDef        huart;
    vmxDeckHalUartRxByteFn_t  rxByteCb;
    vmxDeckHalUartTxEmptyFn_t txEmptyCb;
    void                     *pCbCtx;
} stm32Uart_t;

_Static_assert(
    sizeof(stm32Uart_t) <= VMXDECK_HAL_UART_STORAGE_SIZE,
    "VMXDECK_HAL_UART_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Uart_t) <= 8U,
    "stm32Uart_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(vmxDeckHalUartObj_t, storage) % 8U) == 0U,
    "vmxDeckHalUartObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static USART_TypeDef *s_mapUart(vmxDeckUartId_t id);
static void           s_enableUartClk(vmxDeckUartId_t id);
static IRQn_Type      s_mapUartIrqn(vmxDeckUartId_t id);
static bool           s_uartEnableRxIrq(void *pCtx);
static void           s_uartSetTxIrq(void *pCtx, bool bEnable);
static bool           s_uartTransmitBlocking(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static void s_uartWriteByteIsr(void *pCtx, uint8_t byte);

/* ==== Static Constants ==================================================== */

static const vmxDeckHalUartOps_t stm32UartOps = {
    .enableRxIrq      = s_uartEnableRxIrq,
    .setTxIrq         = s_uartSetTxIrq,
    .transmitBlocking = s_uartTransmitBlocking,
    .writeByteIsr     = s_uartWriteByteIsr,
};

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckHalUartCreate
(
    vmxDeckHalUartObj_t          *pObj,
    const vmxDeckHalUartConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    USART_TypeDef *pUartInst = s_mapUart(pCfg->uart);
    if (pUartInst == NULL)
    {
        return false;
    }

    stm32Uart_t *pHw = (stm32Uart_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->rxByteCb  = pCfg->rxByteCb;
    pHw->txEmptyCb = pCfg->txEmptyCb;
    pHw->pCbCtx    = pCfg->pCbCtx;

    s_enableUartClk(pCfg->uart);
    if (!vmxDeckHalGpioConfigureAf(&pCfg->pinTx) ||
        !vmxDeckHalGpioConfigureAf(&pCfg->pinRx))
    {
        return false;
    }

    IRQn_Type irqn = s_mapUartIrqn(pCfg->uart);
    HAL_NVIC_SetPriority(irqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(irqn);

    pHw->huart.Instance          = pUartInst;
    pHw->huart.Init.BaudRate     = pCfg->baudrate;
    pHw->huart.Init.WordLength   = UART_WORDLENGTH_8B;
    pHw->huart.Init.StopBits     = UART_STOPBITS_1;
    pHw->huart.Init.Parity       = UART_PARITY_NONE;
    pHw->huart.Init.Mode         = UART_MODE_TX_RX;
    pHw->huart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    pHw->huart.Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(&pHw->huart) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32UartOps;
    pObj->iface.pCtx = pHw;
    return true;
}

void
vmxDeckHalUartIrqHandler
(
    vmxDeckHalUartObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Uart_t *pHw = (stm32Uart_t *)pObj->iface.pCtx;
    if (pHw->huart.Instance == NULL)
    {
        return;
    }

    USART_TypeDef *pUart = pHw->huart.Instance;
    uint32_t       sr    = pUart->SR;
    uint32_t       cr1   = pUart->CR1;

    /*
     * Handle RXNE and clear any overrun/framing/noise/parity error flags by
     * reading DR.
     */
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE |
               USART_SR_PE)) != 0U)
    {
        uint8_t byte = (uint8_t)(pUart->DR & 0xFFU);
        if ((sr & USART_SR_RXNE) != 0U && pHw->rxByteCb != NULL)
        {
            pHw->rxByteCb(pHw->pCbCtx, byte);
        }
    }

    /* Handle TXE interrupt for non-blocking frame transmission. */
    if (((sr & USART_SR_TXE) != 0U) && ((cr1 & USART_CR1_TXEIE) != 0U))
    {
        if (pHw->txEmptyCb != NULL)
        {
            pHw->txEmptyCb(pHw->pCbCtx);
        }
        else
        {
            __HAL_UART_DISABLE_IT(&pHw->huart, UART_IT_TXE);
        }
    }
}

/* ==== Static Function Implementations ===================================== */

static USART_TypeDef *
s_mapUart
(
    vmxDeckUartId_t id
)
{
    switch (id)
    {
        case VMXDECK_UART_1: return USART1;
        case VMXDECK_UART_2: return USART2;
        case VMXDECK_UART_6: return USART6;
        default: return NULL;
    }
}

static void
s_enableUartClk
(
    vmxDeckUartId_t id
)
{
    switch (id)
    {
        case VMXDECK_UART_1: __HAL_RCC_USART1_CLK_ENABLE(); break;
        case VMXDECK_UART_2: __HAL_RCC_USART2_CLK_ENABLE(); break;
        case VMXDECK_UART_6: __HAL_RCC_USART6_CLK_ENABLE(); break;
        default: break;
    }
}

static IRQn_Type
s_mapUartIrqn
(
    vmxDeckUartId_t id
)
{
    switch (id)
    {
        case VMXDECK_UART_1: return USART1_IRQn;
        case VMXDECK_UART_2: return USART2_IRQn;
        case VMXDECK_UART_6: return USART6_IRQn;
        default: return USART1_IRQn;
    }
}

static bool
s_uartEnableRxIrq
(
    void *pCtx
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw == NULL || pHw->huart.Instance == NULL)
    {
        return false;
    }
    __HAL_UART_ENABLE_IT(&pHw->huart, UART_IT_RXNE);
    return true;
}

static void
s_uartSetTxIrq
(
    void *pCtx,
    bool  bEnable
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw == NULL || pHw->huart.Instance == NULL)
    {
        return;
    }
    if (bEnable)
    {
        __HAL_UART_ENABLE_IT(&pHw->huart, UART_IT_TXE);
    }
    else
    {
        __HAL_UART_DISABLE_IT(&pHw->huart, UART_IT_TXE);
    }
}

static bool
s_uartTransmitBlocking
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw == NULL || pHw->huart.Instance == NULL || pData == NULL ||
        len == 0U)
    {
        return false;
    }
    return HAL_UART_Transmit(&pHw->huart, pData, len, timeoutMs) == HAL_OK;
}

static void
s_uartWriteByteIsr
(
    void   *pCtx,
    uint8_t byte
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw != NULL && pHw->huart.Instance != NULL)
    {
        pHw->huart.Instance->DR = byte;
    }
}
