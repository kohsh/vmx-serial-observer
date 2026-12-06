/**
 * @file stm32_map.h
 * @brief Private STM32F411CE enum-to-register/clock/IRQ translation helpers.
 *
 * Strictly private to STM32 HAL implementation files; never exposed to drivers or application code.
 */
#pragma once

#include <vso/hal/types.h>

#include <stm32f4xx_hal.h>

static inline GPIO_TypeDef *vso_map_gpio_port(vso_gpio_port_t port)
{
    switch (port)
    {
        case VSO_GPIO_PORT_A: return GPIOA;
        case VSO_GPIO_PORT_B: return GPIOB;
        case VSO_GPIO_PORT_C: return GPIOC;
        case VSO_GPIO_PORT_D: return GPIOD;
        case VSO_GPIO_PORT_E: return GPIOE;
        case VSO_GPIO_PORT_H: return GPIOH;
        default:              return NULL;
    }
}

static inline uint16_t vso_map_gpio_pin(uint8_t pin)
{
    return (pin < 16u) ? (uint16_t)(1u << pin) : 0u;
}

static inline uint32_t vso_map_gpio_mode(vso_gpio_mode_t mode)
{
    switch (mode)
    {
        case VSO_GPIO_MODE_INPUT:     return GPIO_MODE_INPUT;
        case VSO_GPIO_MODE_OUTPUT_PP: return GPIO_MODE_OUTPUT_PP;
        case VSO_GPIO_MODE_OUTPUT_OD: return GPIO_MODE_OUTPUT_OD;
        default:                      return GPIO_MODE_INPUT;
    }
}

static inline uint32_t vso_map_gpio_pull(vso_gpio_pull_t pull)
{
    switch (pull)
    {
        case VSO_GPIO_PULL_NONE: return GPIO_NOPULL;
        case VSO_GPIO_PULL_UP:   return GPIO_PULLUP;
        case VSO_GPIO_PULL_DOWN: return GPIO_PULLDOWN;
        default:                 return GPIO_NOPULL;
    }
}

static inline uint32_t vso_map_gpio_speed(vso_gpio_speed_t speed)
{
    switch (speed)
    {
        case VSO_GPIO_SPEED_LOW:       return GPIO_SPEED_FREQ_LOW;
        case VSO_GPIO_SPEED_MEDIUM:    return GPIO_SPEED_FREQ_MEDIUM;
        case VSO_GPIO_SPEED_HIGH:      return GPIO_SPEED_FREQ_HIGH;
        case VSO_GPIO_SPEED_VERY_HIGH: return GPIO_SPEED_FREQ_VERY_HIGH;
        default:                       return GPIO_SPEED_FREQ_LOW;
    }
}

static inline void vso_enable_gpio_clk(vso_gpio_port_t port)
{
    switch (port)
    {
        case VSO_GPIO_PORT_A: __HAL_RCC_GPIOA_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_B: __HAL_RCC_GPIOB_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_C: __HAL_RCC_GPIOC_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_D: __HAL_RCC_GPIOD_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_E: __HAL_RCC_GPIOE_CLK_ENABLE(); break;
        case VSO_GPIO_PORT_H: __HAL_RCC_GPIOH_CLK_ENABLE(); break;
        default: break;
    }
}

static inline void vso_init_af_pin(const vso_gpio_af_pin_t *af)
{
    if (af == NULL)
    {
        return;
    }
    GPIO_TypeDef *port = vso_map_gpio_port(af->port);
    uint16_t      pin  = vso_map_gpio_pin(af->pin);
    if (port == NULL || pin == 0u)
    {
        return;
    }

    vso_enable_gpio_clk(af->port);

    GPIO_InitTypeDef gpio = { 0 };
    gpio.Pin       = pin;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = vso_map_gpio_pull(af->pull);
    gpio.Speed     = vso_map_gpio_speed(af->speed);
    gpio.Alternate = (uint32_t)af->alternate;
    HAL_GPIO_Init(port, &gpio);
}

static inline TIM_TypeDef *vso_map_timer(vso_timer_id_t id)
{
    switch (id)
    {
        case VSO_TIMER_1:  return TIM1;
        case VSO_TIMER_2:  return TIM2;
        case VSO_TIMER_3:  return TIM3;
        case VSO_TIMER_4:  return TIM4;
        case VSO_TIMER_5:  return TIM5;
        case VSO_TIMER_9:  return TIM9;
        case VSO_TIMER_10: return TIM10;
        case VSO_TIMER_11: return TIM11;
        default:           return NULL;
    }
}

static inline void vso_enable_timer_clk(vso_timer_id_t id)
{
    switch (id)
    {
        case VSO_TIMER_1:  __HAL_RCC_TIM1_CLK_ENABLE();  break;
        case VSO_TIMER_2:  __HAL_RCC_TIM2_CLK_ENABLE();  break;
        case VSO_TIMER_3:  __HAL_RCC_TIM3_CLK_ENABLE();  break;
        case VSO_TIMER_4:  __HAL_RCC_TIM4_CLK_ENABLE();  break;
        case VSO_TIMER_5:  __HAL_RCC_TIM5_CLK_ENABLE();  break;
        case VSO_TIMER_9:  __HAL_RCC_TIM9_CLK_ENABLE();  break;
        case VSO_TIMER_10: __HAL_RCC_TIM10_CLK_ENABLE(); break;
        case VSO_TIMER_11: __HAL_RCC_TIM11_CLK_ENABLE(); break;
        default: break;
    }
}

static inline IRQn_Type vso_map_timer_irqn(vso_timer_id_t id)
{
    switch (id)
    {
        case VSO_TIMER_2:  return TIM2_IRQn;
        case VSO_TIMER_3:  return TIM3_IRQn;
        case VSO_TIMER_4:  return TIM4_IRQn;
        case VSO_TIMER_5:  return TIM5_IRQn;
        case VSO_TIMER_11: return TIM1_TRG_COM_TIM11_IRQn;
        default:           return TIM1_TRG_COM_TIM11_IRQn;
    }
}

static inline uint32_t vso_map_timer_channel(vso_timer_channel_t ch)
{
    switch (ch)
    {
        case VSO_TIMER_CH_1: return TIM_CHANNEL_1;
        case VSO_TIMER_CH_2: return TIM_CHANNEL_2;
        case VSO_TIMER_CH_3: return TIM_CHANNEL_3;
        case VSO_TIMER_CH_4: return TIM_CHANNEL_4;
        default:             return TIM_CHANNEL_1;
    }
}

static inline SPI_TypeDef *vso_map_spi(vso_spi_id_t id)
{
    switch (id)
    {
        case VSO_SPI_1: return SPI1;
        case VSO_SPI_2: return SPI2;
        case VSO_SPI_3: return SPI3;
        default:        return NULL;
    }
}

static inline void vso_enable_spi_clk(vso_spi_id_t id)
{
    switch (id)
    {
        case VSO_SPI_1: __HAL_RCC_SPI1_CLK_ENABLE(); break;
        case VSO_SPI_2: __HAL_RCC_SPI2_CLK_ENABLE(); break;
        case VSO_SPI_3: __HAL_RCC_SPI3_CLK_ENABLE(); break;
        default: break;
    }
}

static inline uint32_t vso_map_spi_prescaler(vso_spi_prescaler_t p)
{
    switch (p)
    {
        case VSO_SPI_PRESCALER_2:   return SPI_BAUDRATEPRESCALER_2;
        case VSO_SPI_PRESCALER_4:   return SPI_BAUDRATEPRESCALER_4;
        case VSO_SPI_PRESCALER_8:   return SPI_BAUDRATEPRESCALER_8;
        case VSO_SPI_PRESCALER_16:  return SPI_BAUDRATEPRESCALER_16;
        case VSO_SPI_PRESCALER_32:  return SPI_BAUDRATEPRESCALER_32;
        case VSO_SPI_PRESCALER_64:  return SPI_BAUDRATEPRESCALER_64;
        case VSO_SPI_PRESCALER_128: return SPI_BAUDRATEPRESCALER_128;
        case VSO_SPI_PRESCALER_256: return SPI_BAUDRATEPRESCALER_256;
        default:                    return SPI_BAUDRATEPRESCALER_8;
    }
}

static inline USART_TypeDef *vso_map_uart(vso_uart_id_t id)
{
    switch (id)
    {
        case VSO_UART_1: return USART1;
        case VSO_UART_2: return USART2;
        case VSO_UART_6: return USART6;
        default:         return NULL;
    }
}

static inline void vso_enable_uart_clk(vso_uart_id_t id)
{
    switch (id)
    {
        case VSO_UART_1: __HAL_RCC_USART1_CLK_ENABLE(); break;
        case VSO_UART_2: __HAL_RCC_USART2_CLK_ENABLE(); break;
        case VSO_UART_6: __HAL_RCC_USART6_CLK_ENABLE(); break;
        default: break;
    }
}

static inline IRQn_Type vso_map_uart_irqn(vso_uart_id_t id)
{
    switch (id)
    {
        case VSO_UART_1: return USART1_IRQn;
        case VSO_UART_2: return USART2_IRQn;
        case VSO_UART_6: return USART6_IRQn;
        default:         return USART1_IRQn;
    }
}

static inline DMA_Stream_TypeDef *vso_map_dma_stream(uint8_t controller, uint8_t stream)
{
    static DMA_Stream_TypeDef *const kDma1[8] = {
        DMA1_Stream0, DMA1_Stream1, DMA1_Stream2, DMA1_Stream3,
        DMA1_Stream4, DMA1_Stream5, DMA1_Stream6, DMA1_Stream7
    };
    static DMA_Stream_TypeDef *const kDma2[8] = {
        DMA2_Stream0, DMA2_Stream1, DMA2_Stream2, DMA2_Stream3,
        DMA2_Stream4, DMA2_Stream5, DMA2_Stream6, DMA2_Stream7
    };
    if (stream >= 8u)
    {
        return NULL;
    }
    if (controller == 1u)
    {
        return kDma1[stream];
    }
    if (controller == 2u)
    {
        return kDma2[stream];
    }
    return NULL;
}

static inline IRQn_Type vso_map_dma_irqn(uint8_t controller, uint8_t stream)
{
    static const IRQn_Type kDma1Irq[8] = {
        DMA1_Stream0_IRQn, DMA1_Stream1_IRQn, DMA1_Stream2_IRQn, DMA1_Stream3_IRQn,
        DMA1_Stream4_IRQn, DMA1_Stream5_IRQn, DMA1_Stream6_IRQn, DMA1_Stream7_IRQn
    };
    static const IRQn_Type kDma2Irq[8] = {
        DMA2_Stream0_IRQn, DMA2_Stream1_IRQn, DMA2_Stream2_IRQn, DMA2_Stream3_IRQn,
        DMA2_Stream4_IRQn, DMA2_Stream5_IRQn, DMA2_Stream6_IRQn, DMA2_Stream7_IRQn
    };
    if (stream >= 8u)
    {
        return DMA2_Stream0_IRQn;
    }
    return (controller == 1u) ? kDma1Irq[stream] : kDma2Irq[stream];
}

static inline uint32_t vso_map_dma_channel(uint8_t ch)
{
    static const uint32_t kChan[8] = {
        DMA_CHANNEL_0, DMA_CHANNEL_1, DMA_CHANNEL_2, DMA_CHANNEL_3,
        DMA_CHANNEL_4, DMA_CHANNEL_5, DMA_CHANNEL_6, DMA_CHANNEL_7
    };
    return (ch < 8u) ? kChan[ch] : DMA_CHANNEL_0;
}

static inline void vso_enable_dma_clk(uint8_t controller)
{
    if (controller == 1u)      { __HAL_RCC_DMA1_CLK_ENABLE(); }
    else if (controller == 2u) { __HAL_RCC_DMA2_CLK_ENABLE(); }
}
