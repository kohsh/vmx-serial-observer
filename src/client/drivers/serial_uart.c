/**
 * @file serial_uart.c
 * @brief Lock-free SPSC ring-buffer RXNE + interrupt-driven TX driver for STM32F4 USART1.
 */
#include "serial_uart.h"
#include "board_pinout.h"

#include <vso/wire_protocol/vmx_serial_if.h>

#include <semphr.h>

#include <string.h>

/* ==== Constants & State ================================================== */

#define RX_RING_SIZE        (2048u)
#define RX_RING_MASK        (RX_RING_SIZE - 1u)
#define TX_BUF_SIZE         (VSO_MAX_ENCODED_FRAME_SIZE)

UART_HandleTypeDef g_vsoUart = { 0 };

static uint8_t           s_rxRing[RX_RING_SIZE];
static volatile uint32_t s_rxHead = 0u;
static volatile uint32_t s_rxTail = 0u;

static uint8_t           s_txBuf[TX_BUF_SIZE];
static volatile uint32_t s_txPos    = 0u;
static volatile uint32_t s_txLen    = 0u;

static TaskHandle_t      s_rxTask   = NULL;
static SemaphoreHandle_t s_txDone   = NULL;
static SemaphoreHandle_t s_txMutex  = NULL;

/* ==== Public Functions =================================================== */

bool vso_serial_uart_init(TaskHandle_t rx_notify_task)
{
    s_rxHead = 0u;
    s_rxTail = 0u;
    s_txPos  = 0u;
    s_txLen  = 0u;
    s_rxTask = rx_notify_task;

    if (s_txDone == NULL)
    {
        s_txDone = xSemaphoreCreateBinary();
    }
    if (s_txMutex == NULL)
    {
        s_txMutex = xSemaphoreCreateMutex();
    }
    if (s_txDone == NULL || s_txMutex == NULL)
    {
        return false;
    }

    g_vsoUart.Instance          = VSO_UART_INSTANCE;
    g_vsoUart.Init.BaudRate     = VSO_UART_BAUDRATE;
    g_vsoUart.Init.WordLength   = UART_WORDLENGTH_8B;
    g_vsoUart.Init.StopBits     = UART_STOPBITS_1;
    g_vsoUart.Init.Parity       = UART_PARITY_NONE;
    g_vsoUart.Init.Mode         = UART_MODE_TX_RX;
    g_vsoUart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    g_vsoUart.Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(&g_vsoUart) != HAL_OK)
    {
        return false;
    }

    /* Enable RXNE and error interrupts directly for zero-overhead byte capture. */
    __HAL_UART_ENABLE_IT(&g_vsoUart, UART_IT_RXNE);
    return true;
}

void vso_serial_uart_set_rx_task(TaskHandle_t rx_notify_task)
{
    taskENTER_CRITICAL();
    s_rxTask = rx_notify_task;
    taskEXIT_CRITICAL();
}

size_t vso_serial_uart_read(uint8_t *dst, size_t max_len)
{
    if (dst == NULL || max_len == 0u)
    {
        return 0u;
    }

    size_t   count = 0u;
    uint32_t tail  = s_rxTail;
    uint32_t head  = s_rxHead;

    while (count < max_len && tail != head)
    {
        dst[count++] = s_rxRing[tail & RX_RING_MASK];
        tail++;
    }

    s_rxTail = tail;
    return count;
}

bool vso_serial_uart_write(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0u || len > TX_BUF_SIZE)
    {
        return false;
    }

    if (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING)
    {
        return HAL_UART_Transmit(&g_vsoUart, (const uint8_t *)data, (uint16_t)len, 250u) == HAL_OK;
    }

    if (xSemaphoreTake(s_txMutex, pdMS_TO_TICKS(250u)) != pdTRUE)
    {
        return false;
    }

    memcpy(s_txBuf, data, len);
    s_txPos = 0u;
    s_txLen = (uint32_t)len;

    /* Ensure semaphore is clear before arming TXE interrupt. */
    (void)xSemaphoreTake(s_txDone, 0u);
    __HAL_UART_ENABLE_IT(&g_vsoUart, UART_IT_TXE);

    BaseType_t ok = xSemaphoreTake(s_txDone, pdMS_TO_TICKS(500u));
    if (ok != pdTRUE)
    {
        __HAL_UART_DISABLE_IT(&g_vsoUart, UART_IT_TXE);
        s_txLen = 0u;
    }

    (void)xSemaphoreGive(s_txMutex);
    return (ok == pdTRUE);
}

void vso_serial_uart_write_str(const char *str)
{
    if (str == NULL)
    {
        return;
    }
    size_t len = strlen(str);
    size_t off = 0u;
    while (off < len)
    {
        size_t chunk = len - off;
        if (chunk > TX_BUF_SIZE)
        {
            chunk = TX_BUF_SIZE;
        }
        (void)vso_serial_uart_write((const uint8_t *)&str[off], chunk);
        off += chunk;
    }
}

void vso_serial_uart_irq_handler(void)
{
    USART_TypeDef *uart = g_vsoUart.Instance;
    uint32_t       sr   = uart->SR;
    uint32_t       cr1  = uart->CR1;
    BaseType_t     woken = pdFALSE;

    /* Handle RXNE and clear any overrun/framing/noise error flags by reading DR. */
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) != 0u)
    {
        uint8_t byte = (uint8_t)(uart->DR & 0xFFu);
        if ((sr & USART_SR_RXNE) != 0u)
        {
            uint32_t head = s_rxHead;
            if ((head - s_rxTail) < RX_RING_SIZE)
            {
                s_rxRing[head & RX_RING_MASK] = byte;
                s_rxHead = head + 1u;
            }

            /* Notify ProtocolTask on COBS frame delimiter or every 64 bytes to batch wakeups. */
            if (s_rxTask != NULL &&
                (byte == VSO_FRAME_DELIMITER || ((s_rxHead - s_rxTail) & 63u) == 0u))
            {
                vTaskNotifyGiveFromISR(s_rxTask, &woken);
            }
        }
    }

    /* Handle TXE interrupt for non-blocking frame transmission. */
    if (((sr & USART_SR_TXE) != 0u) && ((cr1 & USART_CR1_TXEIE) != 0u))
    {
        if (s_txPos < s_txLen)
        {
            uart->DR = s_txBuf[s_txPos++];
        }
        if (s_txPos >= s_txLen)
        {
            __HAL_UART_DISABLE_IT(&g_vsoUart, UART_IT_TXE);
            if (s_txDone != NULL)
            {
                (void)xSemaphoreGiveFromISR(s_txDone, &woken);
            }
        }
    }

    portYIELD_FROM_ISR(woken);
}
