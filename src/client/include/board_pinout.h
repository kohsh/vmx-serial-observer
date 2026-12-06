/**
 * @file board_pinout.h
 * @brief Conflict-free STM32F411CEU6 (WeAct Black Pill) pinout, timer, DMA, and NVIC map.
 *
 * All peripheral assignments preserve SWD (PA13/PA14), USB-C OTG FS (PA11/PA12),
 * onboard LED (PC13), onboard KEY button (PA0), BOOT1 (PB2), and HSE/LSE crystals.
 * See `docs/wiring_diagram.svg` for the full visual schematic.
 *
 * @defgroup vso_client_firmware STM32F411CE FreeRTOS Client Firmware
 * @brief Bare-metal FreeRTOS V11.3.3 application, Black Pill pinout, and HAL peripheral
 *        drivers targeting the STM32F411CEU6 + GMT020-02 ST7789VW LCD + dual EC11 encoders.
 * @{
 */
#pragma once

#include <stdint.h>

/* ==== Display Geometry (GMT020-02, ST7789VW, Horizontal Landscape) ======= */
#define VSO_LCD_WIDTH               ( 320u )
#define VSO_LCD_HEIGHT              ( 240u )
#define VSO_LCD_STRIP_HEIGHT        ( 24u )
#define VSO_LCD_STRIP_COUNT         ( VSO_LCD_HEIGHT / VSO_LCD_STRIP_HEIGHT )

/* ==== GMT020-02 LCD (SPI1 + GPIO Control + TIM2_CH2 PWM Backlight) ======= */
/* Right Header (top-to-bottom): PA7 (SDA/MOSI), PA5 (SCL/SCK), PA4 (RST),   */
/*                               PA3 (DC), PA2 (CS), PA1 (TIM2_CH2 PWM BL)   */
#define VSO_LCD_SPI                 SPI1
#define VSO_LCD_SCK_PORT            GPIOA
#define VSO_LCD_SCK_PIN             GPIO_PIN_5
#define VSO_LCD_MOSI_PORT           GPIOA
#define VSO_LCD_MOSI_PIN            GPIO_PIN_7
#define VSO_LCD_SPI_AF              GPIO_AF5_SPI1

#define VSO_LCD_RST_PORT            GPIOA
#define VSO_LCD_RST_PIN             GPIO_PIN_4
#define VSO_LCD_DC_PORT             GPIOA
#define VSO_LCD_DC_PIN              GPIO_PIN_3
#define VSO_LCD_CS_PORT             GPIOA
#define VSO_LCD_CS_PIN              GPIO_PIN_2

#define VSO_LCD_BL_TIM              TIM2
#define VSO_LCD_BL_TIM_CHANNEL      TIM_CHANNEL_2
#define VSO_LCD_BL_PORT             GPIOA
#define VSO_LCD_BL_PIN              GPIO_PIN_1
#define VSO_LCD_BL_AF               GPIO_AF1_TIM2

/* ==== Encoder 1: Select / Nav + Mode Cycle (Contiguous Left Header) ====== */
#define VSO_ENC1_TIM                TIM4
#define VSO_ENC1_A_PORT             GPIOB
#define VSO_ENC1_A_PIN              GPIO_PIN_6   /* TIM4_CH1 (AF2) */
#define VSO_ENC1_B_PORT             GPIOB
#define VSO_ENC1_B_PIN              GPIO_PIN_7   /* TIM4_CH2 (AF2) */
#define VSO_ENC1_TIM_AF             GPIO_AF2_TIM4
#define VSO_ENC1_SW_PORT            GPIOB
#define VSO_ENC1_SW_PIN             GPIO_PIN_8   /* Active-low, internal pull-up */

/* ==== Encoder 2: Volume + Mute Toggle (Contiguous Left Header) =========== */
#define VSO_ENC2_TIM                TIM3
#define VSO_ENC2_A_PORT             GPIOB
#define VSO_ENC2_A_PIN              GPIO_PIN_4   /* TIM3_CH1 (AF2) */
#define VSO_ENC2_B_PORT             GPIOB
#define VSO_ENC2_B_PIN              GPIO_PIN_5   /* TIM3_CH2 (AF2) */
#define VSO_ENC2_TIM_AF             GPIO_AF2_TIM3
#define VSO_ENC2_SW_PORT            GPIOB
#define VSO_ENC2_SW_PIN             GPIO_PIN_3   /* Active-low, internal pull-up */

/* ==== Host Serial Links: USB-C OTG FS CDC (PA11/PA12) + USART1 Fallback == */
#define VSO_USB_PORT                GPIOA
#define VSO_USB_DM_PIN              GPIO_PIN_11
#define VSO_USB_DP_PIN              GPIO_PIN_12
#define VSO_USB_AF                  GPIO_AF10_OTG_FS

#define VSO_UART_INSTANCE           USART1
#define VSO_UART_BAUDRATE           ( 115200u )
#define VSO_UART_TX_PORT            GPIOA
#define VSO_UART_TX_PIN             GPIO_PIN_9
#define VSO_UART_RX_PORT            GPIOA
#define VSO_UART_RX_PIN             GPIO_PIN_10
#define VSO_UART_AF                 GPIO_AF7_USART1

/* ==== Onboard Status LED (Black Pill PC13, active-low) =================== */
#define VSO_LED_PORT                GPIOC
#define VSO_LED_PIN                 GPIO_PIN_13

/* ==== DMA2 Stream Assignments (Zero Overlap on STM32F411CE) ============== */
#define VSO_UART_RX_DMA_STREAM      DMA2_Stream2
#define VSO_UART_RX_DMA_CHANNEL     DMA_CHANNEL_4
#define VSO_UART_RX_DMA_IRQn        DMA2_Stream2_IRQn

#define VSO_SPI_TX_DMA_STREAM       DMA2_Stream3
#define VSO_SPI_TX_DMA_CHANNEL      DMA_CHANNEL_3
#define VSO_SPI_TX_DMA_IRQn         DMA2_Stream3_IRQn

#define VSO_UART_TX_DMA_STREAM      DMA2_Stream7
#define VSO_UART_TX_DMA_CHANNEL     DMA_CHANNEL_4
#define VSO_UART_TX_DMA_IRQn        DMA2_Stream7_IRQn

/* ==== NVIC Preemption Priorities (>= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5) */
#define VSO_IRQ_PRIO_USB            ( 6u )
#define VSO_IRQ_PRIO_UART           ( 6u )
#define VSO_IRQ_PRIO_UART_DMA       ( 6u )
#define VSO_IRQ_PRIO_SPI_DMA        ( 7u )

/** @} */ /* end of vso_client_firmware */
