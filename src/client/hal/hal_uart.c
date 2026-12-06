/**
 * @file hal_uart.c
 * @brief STM32F4 USART HAL implementation (opaque handle, zero globals).
 */
#include "hal_uart.h"
#include "internal/stm32_map.h"

#include <stddef.h>
#include <string.h>

struct vso_hal_uart_handle
{
    UART_HandleTypeDef       huart;
    vso_hal_uart_rx_byte_fn  rx_byte_cb;
    vso_hal_uart_tx_empty_fn tx_empty_cb;
    void                    *cb_ctx;
};

_Static_assert(sizeof(struct vso_hal_uart_handle) <= sizeof(vso_hal_uart_storage_t),
               "VSO_HAL_UART_STORAGE_SIZE is too small");
_Static_assert(_Alignof(struct vso_hal_uart_handle) <= _Alignof(vso_hal_uart_storage_t),
               "vso_hal_uart_storage_t alignment is insufficient");

static bool stm32_uart_enable_rx_irq(void *ctx)
{
    struct vso_hal_uart_handle *hw = (struct vso_hal_uart_handle *)ctx;
    if (hw == NULL || hw->huart.Instance == NULL)
    {
        return false;
    }
    __HAL_UART_ENABLE_IT(&hw->huart, UART_IT_RXNE);
    return true;
}

static void stm32_uart_set_tx_irq(void *ctx, bool enable)
{
    struct vso_hal_uart_handle *hw = (struct vso_hal_uart_handle *)ctx;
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
    struct vso_hal_uart_handle *hw = (struct vso_hal_uart_handle *)ctx;
    if (hw == NULL || hw->huart.Instance == NULL || data == NULL || len == 0u)
    {
        return false;
    }
    return HAL_UART_Transmit(&hw->huart, data, len, timeout_ms) == HAL_OK;
}

static void stm32_uart_write_byte_isr(void *ctx, uint8_t byte)
{
    struct vso_hal_uart_handle *hw = (struct vso_hal_uart_handle *)ctx;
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

vso_hal_uart_handle_t *vso_hal_uart_init(
    vso_hal_uart_storage_t      *storage,
    const vso_hal_uart_config_t *cfg)
{
    if (storage == NULL || cfg == NULL)
    {
        return NULL;
    }

    USART_TypeDef *uart_inst = vso_map_uart(cfg->uart);
    if (uart_inst == NULL)
    {
        return NULL;
    }

    struct vso_hal_uart_handle *hw = (struct vso_hal_uart_handle *)(void *)storage;
    memset(hw, 0, sizeof(*hw));
    hw->rx_byte_cb  = cfg->rx_byte_cb;
    hw->tx_empty_cb = cfg->tx_empty_cb;
    hw->cb_ctx      = cfg->cb_ctx;

    vso_enable_uart_clk(cfg->uart);
    vso_init_af_pin(&cfg->pin_tx);
    vso_init_af_pin(&cfg->pin_rx);

    IRQn_Type irqn = vso_map_uart_irqn(cfg->uart);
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
        return NULL;
    }

    return hw;
}

vso_hal_uart_t vso_hal_uart_as_interface(vso_hal_uart_handle_t *handle)
{
    vso_hal_uart_t h = { .ops = &kStm32UartOps, .ctx = handle };
    return h;
}

void vso_hal_uart_irq_handler(vso_hal_uart_handle_t *handle)
{
    if (handle == NULL || handle->huart.Instance == NULL)
    {
        return;
    }

    USART_TypeDef *uart = handle->huart.Instance;
    uint32_t       sr   = uart->SR;
    uint32_t       cr1  = uart->CR1;

    /* Handle RXNE and clear any overrun/framing/noise/parity error flags by reading DR. */
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) != 0u)
    {
        uint8_t byte = (uint8_t)(uart->DR & 0xFFu);
        if ((sr & USART_SR_RXNE) != 0u && handle->rx_byte_cb != NULL)
        {
            handle->rx_byte_cb(handle->cb_ctx, byte);
        }
    }

    /* Handle TXE interrupt for non-blocking frame transmission. */
    if (((sr & USART_SR_TXE) != 0u) && ((cr1 & USART_CR1_TXEIE) != 0u))
    {
        if (handle->tx_empty_cb != NULL)
        {
            handle->tx_empty_cb(handle->cb_ctx);
        }
        else
        {
            __HAL_UART_DISABLE_IT(&handle->huart, UART_IT_TXE);
        }
    }
}
