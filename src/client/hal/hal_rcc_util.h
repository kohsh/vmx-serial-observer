/**
 * @file hal_rcc_util.h
 * @brief Internal STM32F411CE RCC peripheral clock enable helpers (instance-pointer driven).
 *
 * @defgroup vso_stm32_hal STM32F411CE HAL Implementations
 * @ingroup vso_client_firmware
 * @brief Stateless STM32CubeF4 HAL adapters implementing @ref vso_hal_if. Every HAL module
 *        operates strictly on instance handles and configuration structs passed by pointer,
 *        with zero global variables and zero board-pinout hardcoding.
 * @{
 */
#pragma once

#include <stm32f4xx_hal.h>

/** @brief Alternate-function GPIO pin descriptor used by STM32 peripheral HAL configs. */
typedef struct vso_stm32_af_pin
{
    GPIO_TypeDef *port;      /**< STM32 GPIO port base (e.g. GPIOA, GPIOB). */
    uint32_t      pin;       /**< STM32 GPIO pin mask (e.g. GPIO_PIN_5). */
    uint32_t      pull;      /**< Pull-up/down configuration (e.g. GPIO_NOPULL, GPIO_PULLUP). */
    uint32_t      speed;     /**< GPIO output speed (e.g. GPIO_SPEED_FREQ_VERY_HIGH). */
    uint32_t      alternate; /**< Alternate function selection (e.g. GPIO_AF5_SPI1). */
} vso_stm32_af_pin_t;

static inline void vso_stm32_enable_gpio_clk(const GPIO_TypeDef *port)
{
    if (port == GPIOA)      { __HAL_RCC_GPIOA_CLK_ENABLE(); }
    else if (port == GPIOB) { __HAL_RCC_GPIOB_CLK_ENABLE(); }
    else if (port == GPIOC) { __HAL_RCC_GPIOC_CLK_ENABLE(); }
    else if (port == GPIOD) { __HAL_RCC_GPIOD_CLK_ENABLE(); }
    else if (port == GPIOE) { __HAL_RCC_GPIOE_CLK_ENABLE(); }
    else if (port == GPIOH) { __HAL_RCC_GPIOH_CLK_ENABLE(); }
}

static inline void vso_stm32_init_af_pin(const vso_stm32_af_pin_t *af)
{
    if (af == NULL || af->port == NULL || af->pin == 0u)
    {
        return;
    }

    vso_stm32_enable_gpio_clk(af->port);

    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin       = af->pin;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = af->pull;
    gpio.Speed     = af->speed;
    gpio.Alternate = af->alternate;
    HAL_GPIO_Init(af->port, &gpio);
}

static inline void vso_stm32_enable_tim_clk(const TIM_TypeDef *tim)
{
    if (tim == TIM1)       { __HAL_RCC_TIM1_CLK_ENABLE(); }
    else if (tim == TIM2)  { __HAL_RCC_TIM2_CLK_ENABLE(); }
    else if (tim == TIM3)  { __HAL_RCC_TIM3_CLK_ENABLE(); }
    else if (tim == TIM4)  { __HAL_RCC_TIM4_CLK_ENABLE(); }
    else if (tim == TIM5)  { __HAL_RCC_TIM5_CLK_ENABLE(); }
    else if (tim == TIM9)  { __HAL_RCC_TIM9_CLK_ENABLE(); }
    else if (tim == TIM10) { __HAL_RCC_TIM10_CLK_ENABLE(); }
    else if (tim == TIM11) { __HAL_RCC_TIM11_CLK_ENABLE(); }
}

static inline void vso_stm32_enable_spi_clk(const SPI_TypeDef *spi)
{
    if (spi == SPI1)      { __HAL_RCC_SPI1_CLK_ENABLE(); }
    else if (spi == SPI2) { __HAL_RCC_SPI2_CLK_ENABLE(); }
    else if (spi == SPI3) { __HAL_RCC_SPI3_CLK_ENABLE(); }
#if defined(SPI4)
    else if (spi == SPI4) { __HAL_RCC_SPI4_CLK_ENABLE(); }
#endif
#if defined(SPI5)
    else if (spi == SPI5) { __HAL_RCC_SPI5_CLK_ENABLE(); }
#endif
}

static inline void vso_stm32_enable_uart_clk(const USART_TypeDef *uart)
{
    if (uart == USART1)      { __HAL_RCC_USART1_CLK_ENABLE(); }
    else if (uart == USART2) { __HAL_RCC_USART2_CLK_ENABLE(); }
    else if (uart == USART6) { __HAL_RCC_USART6_CLK_ENABLE(); }
}

static inline void vso_stm32_enable_dma_clk(const DMA_Stream_TypeDef *stream)
{
    if (stream == NULL)
    {
        return;
    }
    uintptr_t addr = (uintptr_t)stream;
    if (addr >= (uintptr_t)DMA2_BASE)
    {
        __HAL_RCC_DMA2_CLK_ENABLE();
    }
    else
    {
        __HAL_RCC_DMA1_CLK_ENABLE();
    }
}

/** @} */ /* end of vso_stm32_hal */
