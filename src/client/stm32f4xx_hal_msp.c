/**
 * @file stm32f4xx_hal_msp.c
 * @ingroup vso_client_firmware
 * @brief STM32F411CE HAL MSP (clock, GPIO AF, DMA2, and NVIC) initialization callbacks.
 */
#include "board_pinout.h"
#include "drivers/st7789.h"

#include <stm32f4xx_hal.h>

void HAL_MspInit(void)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
}

void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    if (huart->Instance == VSO_UART_INSTANCE)
    {
        __HAL_RCC_USART1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();

        GPIO_InitTypeDef gpio = { 0 };
        gpio.Pin       = VSO_UART_TX_PIN | VSO_UART_RX_PIN;
        gpio.Mode      = GPIO_MODE_AF_PP;
        gpio.Pull      = GPIO_PULLUP;
        gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
        gpio.Alternate = VSO_UART_AF;
        HAL_GPIO_Init(VSO_UART_TX_PORT, &gpio);

        HAL_NVIC_SetPriority(USART1_IRQn, VSO_IRQ_PRIO_UART, 0u);
        HAL_NVIC_EnableIRQ(USART1_IRQn);
    }
}

void HAL_UART_MspDeInit(UART_HandleTypeDef *huart)
{
    if (huart->Instance == VSO_UART_INSTANCE)
    {
        __HAL_RCC_USART1_CLK_DISABLE();
        HAL_GPIO_DeInit(VSO_UART_TX_PORT, VSO_UART_TX_PIN | VSO_UART_RX_PIN);
        HAL_NVIC_DisableIRQ(USART1_IRQn);
    }
}

void HAL_SPI_MspInit(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == VSO_LCD_SPI)
    {
        __HAL_RCC_SPI1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();
        __HAL_RCC_DMA2_CLK_ENABLE();

        GPIO_InitTypeDef gpio = { 0 };
        gpio.Pin       = VSO_LCD_SCK_PIN | VSO_LCD_MOSI_PIN;
        gpio.Mode      = GPIO_MODE_AF_PP;
        gpio.Pull      = GPIO_NOPULL;
        gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
        gpio.Alternate = VSO_LCD_SPI_AF;
        HAL_GPIO_Init(VSO_LCD_SCK_PORT, &gpio);

        /* SPI1_TX -> DMA2 Stream 3 Channel 3. */
        g_vsoSpiTxDma.Instance                 = VSO_SPI_TX_DMA_STREAM;
        g_vsoSpiTxDma.Init.Channel             = VSO_SPI_TX_DMA_CHANNEL;
        g_vsoSpiTxDma.Init.Direction           = DMA_MEMORY_TO_PERIPH;
        g_vsoSpiTxDma.Init.PeriphInc           = DMA_PINC_DISABLE;
        g_vsoSpiTxDma.Init.MemInc              = DMA_MINC_ENABLE;
        g_vsoSpiTxDma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        g_vsoSpiTxDma.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
        g_vsoSpiTxDma.Init.Mode                = DMA_NORMAL;
        g_vsoSpiTxDma.Init.Priority            = DMA_PRIORITY_MEDIUM;
        g_vsoSpiTxDma.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;

        (void)HAL_DMA_Init(&g_vsoSpiTxDma);
        __HAL_LINKDMA(hspi, hdmatx, g_vsoSpiTxDma);

        HAL_NVIC_SetPriority(VSO_SPI_TX_DMA_IRQn, VSO_IRQ_PRIO_SPI_DMA, 0u);
        HAL_NVIC_EnableIRQ(VSO_SPI_TX_DMA_IRQn);
    }
}

void HAL_SPI_MspDeInit(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == VSO_LCD_SPI)
    {
        __HAL_RCC_SPI1_CLK_DISABLE();
        HAL_GPIO_DeInit(VSO_LCD_SCK_PORT, VSO_LCD_SCK_PIN | VSO_LCD_MOSI_PIN);
        (void)HAL_DMA_DeInit(hspi->hdmatx);
        HAL_NVIC_DisableIRQ(VSO_SPI_TX_DMA_IRQn);
    }
}

void HAL_TIM_PWM_MspInit(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == VSO_LCD_BL_TIM)
    {
        __HAL_RCC_TIM2_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();

        GPIO_InitTypeDef gpio = { 0 };
        gpio.Pin       = VSO_LCD_BL_PIN;
        gpio.Mode      = GPIO_MODE_AF_PP;
        gpio.Pull      = GPIO_NOPULL;
        gpio.Speed     = GPIO_SPEED_FREQ_LOW;
        gpio.Alternate = VSO_LCD_BL_AF;
        HAL_GPIO_Init(VSO_LCD_BL_PORT, &gpio);
    }
}

void HAL_TIM_Encoder_MspInit(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == VSO_ENC1_TIM)
    {
        __HAL_RCC_TIM4_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();

        GPIO_InitTypeDef gpio = { 0 };
        gpio.Pin       = VSO_ENC1_A_PIN | VSO_ENC1_B_PIN;
        gpio.Mode      = GPIO_MODE_AF_PP;
        gpio.Pull      = GPIO_PULLUP;
        gpio.Speed     = GPIO_SPEED_FREQ_LOW;
        gpio.Alternate = VSO_ENC1_TIM_AF;
        HAL_GPIO_Init(VSO_ENC1_A_PORT, &gpio);
    }
    else if (htim->Instance == VSO_ENC2_TIM)
    {
        __HAL_RCC_TIM3_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();

        GPIO_InitTypeDef gpio = { 0 };
        gpio.Pin       = VSO_ENC2_A_PIN | VSO_ENC2_B_PIN;
        gpio.Mode      = GPIO_MODE_AF_PP;
        gpio.Pull      = GPIO_PULLUP;
        gpio.Speed     = GPIO_SPEED_FREQ_LOW;
        gpio.Alternate = VSO_ENC2_TIM_AF;
        HAL_GPIO_Init(VSO_ENC2_A_PORT, &gpio);
    }
}

void HAL_PCD_MspInit(PCD_HandleTypeDef *hpcd)
{
    if (hpcd->Instance == USB_OTG_FS)
    {
        __HAL_RCC_GPIOA_CLK_ENABLE();
        __HAL_RCC_USB_OTG_FS_CLK_ENABLE();

        GPIO_InitTypeDef gpio = { 0 };
        gpio.Pin       = VSO_USB_DM_PIN | VSO_USB_DP_PIN;
        gpio.Mode      = GPIO_MODE_AF_PP;
        gpio.Pull      = GPIO_NOPULL;
        gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
        gpio.Alternate = VSO_USB_AF;
        HAL_GPIO_Init(VSO_USB_PORT, &gpio);

        HAL_NVIC_SetPriority(OTG_FS_IRQn, VSO_IRQ_PRIO_USB, 0u);
        HAL_NVIC_EnableIRQ(OTG_FS_IRQn);
    }
}

void HAL_PCD_MspDeInit(PCD_HandleTypeDef *hpcd)
{
    if (hpcd->Instance == USB_OTG_FS)
    {
        __HAL_RCC_USB_OTG_FS_CLK_DISABLE();
        HAL_GPIO_DeInit(VSO_USB_PORT, VSO_USB_DM_PIN | VSO_USB_DP_PIN);
        HAL_NVIC_DisableIRQ(OTG_FS_IRQn);
    }
}
