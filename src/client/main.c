/**
 * @file client/main.c
 * @brief STM32F411CE FreeRTOS client firmware entry point and UART bring-up.
 */

/* ==== Application Includes =============================================== */
#include <vso/protocol/vmx_serial_if.h>

#include <stm32f4xx_hal.h>
#include <FreeRTOS.h>
#include <queue.h>
#include <task.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ==== Types & Constants ================================================== */
typedef enum
{
    LED_CMD_TURN_OFF = 0,
    LED_CMD_TURN_ON  = 1
} led_command_t;

#define LED_TASK_STACK_WORDS  ( 256u )
#define LED_TASK_PRIORITY     ( tskIDLE_PRIORITY + 2u )
#define LED_CMD_QUEUE_LEN     ( 8u )

/* ==== Globals ============================================================ */
UART_HandleTypeDef uartHandle = { 0 };

static uint8_t       s_uartRxByte   = 0u;
static QueueHandle_t s_ledCmdQueue  = NULL;

/* ==== Private Functions ================================================== */
static void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}

static void uartWriteString(const char *str)
{
    HAL_UART_Transmit(&uartHandle, (const uint8_t *)str, (uint16_t)strlen(str), 100u);
}

static void initSystemClocks(void)
{
    RCC_OscInitTypeDef rccOscInit = { 0 };
    RCC_ClkInitTypeDef rccClkInit = { 0 };

    // Enable PWR clk
    __HAL_RCC_PWR_CLK_ENABLE();

    // Configure the main internal regulator output voltage
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    // Initialize RCC oscillators (25 MHz HSE -> 96 MHz SYSCLK, 48 MHz PLLQ)
    rccOscInit.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    rccOscInit.HSEState       = RCC_HSE_ON;
    rccOscInit.PLL.PLLState   = RCC_PLL_ON;
    rccOscInit.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    rccOscInit.PLL.PLLM       = 25;
    rccOscInit.PLL.PLLN       = 192;
    rccOscInit.PLL.PLLP       = RCC_PLLP_DIV2;
    rccOscInit.PLL.PLLQ       = 4;
    if (HAL_RCC_OscConfig(&rccOscInit) != HAL_OK)
    {
        Error_Handler();
    }

    // Initialize CPU, AHB and APB clocks
    rccClkInit.ClockType      = RCC_CLOCKTYPE_HCLK   |
                                RCC_CLOCKTYPE_SYSCLK |
                                RCC_CLOCKTYPE_PCLK1  |
                                RCC_CLOCKTYPE_PCLK2;
    rccClkInit.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    rccClkInit.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    rccClkInit.APB1CLKDivider = RCC_HCLK_DIV2;
    rccClkInit.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&rccClkInit, FLASH_LATENCY_3) != HAL_OK)
    {
        Error_Handler();
    }
}

static void initGPIO(void)
{
    GPIO_InitTypeDef gpioInit = { 0 };

    // Enable clocks for GPIO ports
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();

    // PC13 onboard LED (active-low on Black Pill)
    gpioInit.Pin   = GPIO_PIN_13;
    gpioInit.Mode  = GPIO_MODE_OUTPUT_PP;
    gpioInit.Pull  = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;

    HAL_GPIO_Init(GPIOC, &gpioInit);
}

static void initUART(UART_HandleTypeDef *pUARTHandle)
{
    pUARTHandle->Instance          = USART1;
    pUARTHandle->Init.BaudRate     = 115200;
    pUARTHandle->Init.WordLength   = UART_WORDLENGTH_8B;
    pUARTHandle->Init.StopBits     = UART_STOPBITS_1;
    pUARTHandle->Init.Parity       = UART_PARITY_NONE;
    pUARTHandle->Init.Mode         = UART_MODE_TX_RX;
    pUARTHandle->Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    pUARTHandle->Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(pUARTHandle) != HAL_OK)
    {
        Error_Handler();
    }
}

static void vLedControlTask(void *pvParameters)
{
    (void)pvParameters;

    // Power-on banner and initial LED state (active-low PC13 -> ON)
    uartWriteString("\r\nDevice powered on (FreeRTOS)...\r\n\r\n");
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);
    uartWriteString("LED ON\r\n");

    // Start interrupt-driven RX once scheduler and queue are live
    HAL_UART_Receive_IT(&uartHandle, &s_uartRxByte, 1u);

    led_command_t cmd = LED_CMD_TURN_ON;
    for (;;)
    {
        if (xQueueReceive(s_ledCmdQueue, &cmd, portMAX_DELAY) == pdPASS)
        {
            if (cmd == LED_CMD_TURN_OFF)
            {
                HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);
                uartWriteString("LED OFF\r\n");
            }
            else if (cmd == LED_CMD_TURN_ON)
            {
                HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);
                uartWriteString("LED ON\r\n");
            }
        }
    }
}

/* ==== HAL & FreeRTOS Callbacks =========================================== */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance != USART1)
    {
        return;
    }

    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    if (s_ledCmdQueue != NULL)
    {
        led_command_t cmd;
        if (s_uartRxByte == '1')
        {
            cmd = LED_CMD_TURN_OFF;
            (void)xQueueSendFromISR(s_ledCmdQueue, &cmd, &xHigherPriorityTaskWoken);
        }
        else if (s_uartRxByte == '2')
        {
            cmd = LED_CMD_TURN_ON;
            (void)xQueueSendFromISR(s_ledCmdQueue, &cmd, &xHigherPriorityTaskWoken);
        }
    }

    HAL_UART_Receive_IT(&uartHandle, &s_uartRxByte, 1u);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    Error_Handler();
}

void vApplicationMallocFailedHook(void)
{
    Error_Handler();
}

/* ==== Entry Point ======================================================== */

int main(void)
{
    HAL_Init();
    initSystemClocks();
    initGPIO();
    initUART(&uartHandle);

    s_ledCmdQueue = xQueueCreate(LED_CMD_QUEUE_LEN, sizeof(led_command_t));
    if (s_ledCmdQueue == NULL)
    {
        Error_Handler();
    }

    BaseType_t created = xTaskCreate(
        vLedControlTask,
        "led_ctrl",
        LED_TASK_STACK_WORDS,
        NULL,
        LED_TASK_PRIORITY,
        NULL);
    if (created != pdPASS)
    {
        Error_Handler();
    }

    vTaskStartScheduler();

    /* Should never return unless the scheduler fails to allocate idle/timer resources. */
    Error_Handler();
    return 0;
}
