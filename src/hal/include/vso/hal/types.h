/**
 * @file types.h
 * @brief Platform-neutral peripheral identifiers and pin configuration enums.
 *
 * Exposes zero MCU-vendor headers, register structs, or peripheral macros. Concrete
 * platform translations (e.g. STM32F4, future ESP32/Arduino backends) live strictly
 * inside `src/hal/<backend>/`.
 *
 * @defgroup vso_hal Portable Hardware Abstraction Layer (HAL)
 * @brief Target-swappable C11 hardware abstraction interfaces (`vso::hal_if`) and
 *        factory-dispatched platform implementations (`vso::hal`, currently STM32F4
 *        via `VSO_HAL_BACKEND=stm32f4`).
 * @{
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Portable GPIO port identifiers. */
typedef enum vso_gpio_port
{
    VSO_GPIO_PORT_A = 0u,
    VSO_GPIO_PORT_B,
    VSO_GPIO_PORT_C,
    VSO_GPIO_PORT_D,
    VSO_GPIO_PORT_E,
    VSO_GPIO_PORT_H
} vso_gpio_port_t;

/** @brief Portable GPIO direction / output driver modes. */
typedef enum vso_gpio_mode
{
    VSO_GPIO_MODE_INPUT = 0u,
    VSO_GPIO_MODE_OUTPUT_PP,
    VSO_GPIO_MODE_OUTPUT_OD
} vso_gpio_mode_t;

/** @brief Portable GPIO internal pull resistor modes. */
typedef enum vso_gpio_pull
{
    VSO_GPIO_PULL_NONE = 0u,
    VSO_GPIO_PULL_UP,
    VSO_GPIO_PULL_DOWN
} vso_gpio_pull_t;

/** @brief Portable GPIO slew-rate / output drive speed levels. */
typedef enum vso_gpio_speed
{
    VSO_GPIO_SPEED_LOW = 0u,
    VSO_GPIO_SPEED_MEDIUM,
    VSO_GPIO_SPEED_HIGH,
    VSO_GPIO_SPEED_VERY_HIGH
} vso_gpio_speed_t;

/** @brief Portable alternate-function pin descriptor (pin index `0..15`, AF index `0..15`). */
typedef struct vso_gpio_af_pin
{
    vso_gpio_port_t  port;
    uint8_t          pin;
    vso_gpio_pull_t  pull;
    vso_gpio_speed_t speed;
    uint8_t          alternate;
} vso_gpio_af_pin_t;

/** @brief Portable hardware timer instance identifiers. */
typedef enum vso_timer_id
{
    VSO_TIMER_1 = 0u,
    VSO_TIMER_2,
    VSO_TIMER_3,
    VSO_TIMER_4,
    VSO_TIMER_5,
    VSO_TIMER_9,
    VSO_TIMER_10,
    VSO_TIMER_11
} vso_timer_id_t;

/** @brief Portable hardware timer channel identifiers. */
typedef enum vso_timer_channel
{
    VSO_TIMER_CH_1 = 0u,
    VSO_TIMER_CH_2,
    VSO_TIMER_CH_3,
    VSO_TIMER_CH_4
} vso_timer_channel_t;

/** @brief Portable SPI bus instance identifiers. */
typedef enum vso_spi_id
{
    VSO_SPI_1 = 0u,
    VSO_SPI_2,
    VSO_SPI_3
} vso_spi_id_t;

/** @brief Portable SPI clock divider prescaler options. */
typedef enum vso_spi_prescaler
{
    VSO_SPI_PRESCALER_2 = 0u,
    VSO_SPI_PRESCALER_4,
    VSO_SPI_PRESCALER_8,
    VSO_SPI_PRESCALER_16,
    VSO_SPI_PRESCALER_32,
    VSO_SPI_PRESCALER_64,
    VSO_SPI_PRESCALER_128,
    VSO_SPI_PRESCALER_256
} vso_spi_prescaler_t;

/** @brief Portable DMA stream binding descriptor (`enabled == false` disables DMA). */
typedef struct vso_dma_stream_config
{
    bool     enabled;
    uint8_t  controller; /**< DMA controller number (e.g. 1 or 2). */
    uint8_t  stream;     /**< Stream index (0..7). */
    uint8_t  channel;    /**< Channel selection (0..7). */
    uint32_t irq_prio;   /**< Interrupt preemption priority. */
} vso_dma_stream_config_t;

/** @brief Portable UART instance identifiers. */
typedef enum vso_uart_id
{
    VSO_UART_1 = 0u,
    VSO_UART_2,
    VSO_UART_6
} vso_uart_id_t;

/** @brief Portable USB device controller identifiers. */
typedef enum vso_usb_id
{
    VSO_USB_OTG_FS = 0u
} vso_usb_id_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_hal */
