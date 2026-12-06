/**
 * @file hal_uart.c
 * @brief STM32F4 USART HAL adapter implementation (zero globals).
 */
#include "hal_uart.h"

#include <string.h>

static bool stm32_uart_enable_rx_irq(void *ctx)
{
    vso_stm32_uart_t *hw = (vso_stm32_uart_t *)ctx;
    if (hw == NULL || hw->huart.Instance == NULL)
    {
        return false;
    }
    __HAL_UART_ENABLE_IT(&hw->huart, UART_IT_RXNE);
    return true;
}

static void stm32_uart_set_tx_irq(void *ctx, bool enable)
{
    vso_stm32_uart_t *hw = (vso_stm32_uart_t *)ctx;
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
    vso_stm32_uart_t *hw = (vso_stm32_uart_t *)ctx;
    if (hw == NULL || hw->huart.Instance == NULL || data == NULL || len == 0u)
    {
        return false;
    }
    return HAL_UART_Transmit(&hw->huart, data, len, timeout_ms) == HAL_OK;
}

static void stm32_uart_write_byte_isr(void *ctx, uint8_t byte)
{
    vso_stm32_uart_t *hw = (vso_stm32_uart_t *)ctx;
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

bool vso_stm32_uart_init(vso_stm32_uart_t *hw, const vso_stm32_uart_config_t *cfg)
{
    if (hw == NULL || cfg == NULL || cfg->instance == NULL)
    {
        return false;
    }

    memset(hw, 0, sizeof(*hw));
    hw->rx_byte_cb  = cfg->rx_byte_cb;
    hw->tx_empty_cb = cfg->tx_empty_cb;
    hw->cb_ctx      = cfg->cb_ctx;

    vso_stm32_enable_uart_clk(cfg->instance);
    vso_stm32_init_af_pin(&cfg->pin_tx);
    vso_stm32_init_af_pin(&cfg->pin_rx);

    HAL_NVIC_SetPriority(cfg->irqn, cfg->irq_prio, 0u);
    HAL_NVIC_EnableIRQ(cfg->irqn);

    hw->huart.Instance          = cfg->instance;
    hw->huart.Init.BaudRate     = cfg->baudrate;
    hw->huart.Init.WordLength   = UART_WORDLENGTH_8B;
    hw->huart.Init.StopBits     = UART_STOPBITS_1;
    hw->huart.Init.Parity       = UART_PARITY_NONE;
    hw->huart.Init.Mode         = UART_MODE_TX_RX;
    hw->huart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    hw->huart.Init.OverSampling = UART_OVERSAMPLING_16;

    return HAL_UART_Init(&hw->huart) == HAL_OK;
}

vso_hal_uart_t vso_stm32_uart_as_hal(vso_stm32_uart_t *hw)
{
    vso_hal_uart_t h = { .ops = &kStm32UartOps, .ctx = hw };
    return h;
}

void vso_stm32_uart_irq_handler(vso_stm32_uart_t *hw)
{
    if (hw == NULL || hw->huart.Instance == NULL)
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
