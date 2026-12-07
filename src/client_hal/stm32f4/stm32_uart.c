/**
 * @file stm32_uart.c
 * @brief STM32F4 USART HAL implementation (opaque handle, zero globals).
 */
#include <vso/client_hal/uart.h>

#include <stm32f4xx_hal.h>

#include <stddef.h>
#include <string.h>

static USART_TypeDef *map_uart(vso_uart_id_t id)
{
    switch (id)
    {
        case VSO_UART_1: return USART1;
        case VSO_UART_2: return USART2;
        case VSO_UART_6: return USART6;
        default:         return NULL;
    }
}

static void enable_uart_clk(vso_uart_id_t id)
{
    switch (id)
    {
        case VSO_UART_1: __HAL_RCC_USART1_CLK_ENABLE(); break;
        case VSO_UART_2: __HAL_RCC_USART2_CLK_ENABLE(); break;
        case VSO_UART_6: __HAL_RCC_USART6_CLK_ENABLE(); break;
        default: break;
    }
}

static IRQn_Type map_uart_irqn(vso_uart_id_t id)
{
    switch (id)
    {
        case VSO_UART_1: return USART1_IRQn;
        case VSO_UART_2: return USART2_IRQn;
        case VSO_UART_6: return USART6_IRQn;
        default:         return USART1_IRQn;
    }
}

typedef struct stm32_uart
{
    UART_HandleTypeDef       huart;
    vso_hal_uart_rx_byte_fn  rx_byte_cb;
    vso_hal_uart_tx_empty_fn tx_empty_cb;
    void                    *cb_ctx;
} stm32_uart_t;

_Static_assert(sizeof(stm32_uart_t) <= VSO_HAL_UART_STORAGE_SIZE,
               "VSO_HAL_UART_STORAGE_SIZE is too small");
_Static_assert(_Alignof(stm32_uart_t) <= 8u,
               "stm32_uart_t alignment exceeds storage alignment");
_Static_assert((offsetof(vso_hal_uart_obj_t, storage) % 8u) == 0u,
               "vso_hal_uart_obj_t.storage must be 8-byte aligned");

static bool stm32_uart_enable_rx_irq(void *ctx)
{
    stm32_uart_t *hw = (stm32_uart_t *)ctx;
    if (hw == NULL || hw->huart.Instance == NULL)
    {
        return false;
    }
    __HAL_UART_ENABLE_IT(&hw->huart, UART_IT_RXNE);
    return true;
}

static void stm32_uart_set_tx_irq(void *ctx, bool enable)
{
    stm32_uart_t *hw = (stm32_uart_t *)ctx;
    if (hw == NULL || hw->huart.Instance == NULL)
    {
        return;
    }
    if (enable)
    {
        __HAL_UART_ENABLE_IT(&hw->huart, UART_IT_TXE);
    }
    else
    {
        __HAL_UART_DISABLE_IT(&hw->huart, UART_IT_TXE);
    }
}

static bool stm32_uart_transmit_blocking(
    void          *ctx,
    const uint8_t *data,
    uint16_t       len,
    uint32_t       timeout_ms)
{
    stm32_uart_t *hw = (stm32_uart_t *)ctx;
    if (hw == NULL || hw->huart.Instance == NULL || data == NULL || len == 0u)
    {
        return false;
    }
    return HAL_UART_Transmit(&hw->huart, data, len, timeout_ms) == HAL_OK;
}

static void stm32_uart_write_byte_isr(void *ctx, uint8_t byte)
{
    stm32_uart_t *hw = (stm32_uart_t *)ctx;
    if (hw != NULL && hw->huart.Instance != NULL)
    {
        hw->huart.Instance->DR = byte;
    }
}

static const vso_hal_uart_ops_t kStm32UartOps = {
    .enable_rx_irq     = stm32_uart_enable_rx_irq,
    .set_tx_irq        = stm32_uart_set_tx_irq,
    .transmit_blocking = stm32_uart_transmit_blocking,
    .write_byte_isr    = stm32_uart_write_byte_isr
};

bool vso_hal_uart_create(
    vso_hal_uart_obj_t          *obj,
    const vso_hal_uart_config_t *cfg)
{
    if (obj == NULL || cfg == NULL)
    {
        return false;
    }

    USART_TypeDef *uart_inst = map_uart(cfg->uart);
    if (uart_inst == NULL)
    {
        return false;
    }

    stm32_uart_t *hw = (stm32_uart_t *)(void *)obj->storage;
    memset(hw, 0, sizeof(*hw));
    hw->rx_byte_cb  = cfg->rx_byte_cb;
    hw->tx_empty_cb = cfg->tx_empty_cb;
    hw->cb_ctx      = cfg->cb_ctx;

    enable_uart_clk(cfg->uart);
    if (!vso_hal_gpio_configure_af(&cfg->pin_tx) || !vso_hal_gpio_configure_af(&cfg->pin_rx))
    {
        return false;
    }

    IRQn_Type irqn = map_uart_irqn(cfg->uart);
    HAL_NVIC_SetPriority(irqn, cfg->irq_prio, 0u);
    HAL_NVIC_EnableIRQ(irqn);

    hw->huart.Instance          = uart_inst;
    hw->huart.Init.BaudRate     = cfg->baudrate;
    hw->huart.Init.WordLength   = UART_WORDLENGTH_8B;
    hw->huart.Init.StopBits     = UART_STOPBITS_1;
    hw->huart.Init.Parity       = UART_PARITY_NONE;
    hw->huart.Init.Mode         = UART_MODE_TX_RX;
    hw->huart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    hw->huart.Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(&hw->huart) != HAL_OK)
    {
        return false;
    }

    obj->iface.ops = &kStm32UartOps;
    obj->iface.ctx = hw;
    return true;
}

void vso_hal_uart_irq_handler(vso_hal_uart_obj_t *obj)
{
    if (obj == NULL || obj->iface.ctx == NULL)
    {
        return;
    }
    stm32_uart_t *hw = (stm32_uart_t *)obj->iface.ctx;
    if (hw->huart.Instance == NULL)
    {
        return;
    }

    USART_TypeDef *uart = hw->huart.Instance;
    uint32_t       sr   = uart->SR;
    uint32_t       cr1  = uart->CR1;

    /* Handle RXNE and clear any overrun/framing/noise/parity error flags by reading DR. */
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) != 0u)
    {
        uint8_t byte = (uint8_t)(uart->DR & 0xFFu);
        if ((sr & USART_SR_RXNE) != 0u && hw->rx_byte_cb != NULL)
        {
            hw->rx_byte_cb(hw->cb_ctx, byte);
        }
    }

    /* Handle TXE interrupt for non-blocking frame transmission. */
    if (((sr & USART_SR_TXE) != 0u) && ((cr1 & USART_CR1_TXEIE) != 0u))
    {
        if (hw->tx_empty_cb != NULL)
        {
            hw->tx_empty_cb(hw->cb_ctx);
        }
        else
        {
            __HAL_UART_DISABLE_IT(&hw->huart, UART_IT_TXE);
        }
    }
}
