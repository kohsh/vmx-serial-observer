/**
 * @file board_pinout.h
 * @ingroup vso_client_firmware
 * @brief Conflict-free WeAct Black Pill (STM32F411CEU6) pinout and hardware
 *        constants expressed in platform-neutral @ref vso_client_hal
 *        identifiers (zero STM32 headers).
 *
 * Private to `src/client/boards/stm32f411ce_blackpill/`. Preserves SWD
 * (PA13/PA14), USB-C OTG FS (PA11/PA12), onboard LED (PC13), onboard KEY button
 * (PA0), BOOT1 (PB2), and HSE/LSE crystals. See `docs/wiring_diagram.svg` for
 * the full visual schematic.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vso/client_hal/gpio.h>
#include <vso/client_hal/pwm.h>
#include <vso/client_hal/spi.h>
#include <vso/client_hal/uart.h>
#include <vso/client_hal/usb_pcd.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Defines ============================================================= */

/* Board Identification */
#define VSO_BOARD_NAME             "STM32F411CE"
#define VSO_BOARD_BOOT_BANNER      "STM32F411CE boot (96 MHz, RTOS)"
#define VSO_BOARD_DEBUG_UART_LABEL "USART1 115200"

/* System Clock Tree (25 MHz HSE -> 96 MHz SYSCLK, 48 MHz APB1 & USB) */
#define VSO_CLK_PLL_M             (25U)
#define VSO_CLK_PLL_N             (192U)
#define VSO_CLK_PLL_P             (2U)
#define VSO_CLK_PLL_Q             (4U)
#define VSO_CLK_AHB_DIV           (1U)
#define VSO_CLK_APB1_DIV          (2U)
#define VSO_CLK_APB2_DIV          (1U)
#define VSO_CLK_FLASH_WAIT_STATES (3U)
#define VSO_CLK_VOLTAGE_SCALE     (1U)

/* Dedicated HAL Tick Timebase (TIM11 @ 1 kHz) */
#define VSO_TIMEBASE_TIMER   (11U)
#define VSO_TIMEBASE_TICK_HZ (1000U)

/*
 * GMT020-02 LCD (SPI1 + GPIO Control + TIM2_CH2 PWM Backlight)
 * Right Header: PA7 (MOSI), PA5 (SCK), PA4 (RST), PA3 (DC), PA2 (CS), PA1 (BL)
 */
#define VSO_LCD_SPI           VSO_SPI_1
#define VSO_LCD_SPI_PRESCALER VSO_SPI_PRESCALER_4
#define VSO_LCD_SCK_PORT      VSO_GPIO_PORT_A
#define VSO_LCD_SCK_PIN       (5U)
#define VSO_LCD_MOSI_PORT     VSO_GPIO_PORT_A
#define VSO_LCD_MOSI_PIN      (7U)
#define VSO_LCD_SPI_AF        (5U)

#define VSO_LCD_RST_PORT VSO_GPIO_PORT_A
#define VSO_LCD_RST_PIN  (4U)
#define VSO_LCD_DC_PORT  VSO_GPIO_PORT_A
#define VSO_LCD_DC_PIN   (3U)
#define VSO_LCD_CS_PORT  VSO_GPIO_PORT_A
#define VSO_LCD_CS_PIN   (2U)

#define VSO_LCD_BL_TIMER   (2U)
#define VSO_LCD_BL_CHANNEL VSO_PWM_CH_2
/* 96 MHz / (47 + 1) = 2 MHz -> 20 kHz PWM @ period 99 */
#define VSO_LCD_BL_PRESCALER   (47U)
#define VSO_LCD_BL_PERIOD      (99U)
#define VSO_LCD_BL_MAX_COMPARE (100U)
#define VSO_LCD_BL_PORT        VSO_GPIO_PORT_A
#define VSO_LCD_BL_PIN         (1U)
#define VSO_LCD_BL_AF          (1U)

/* Encoder 1: Select / Nav + Mode Cycle (Contiguous Left Header) */
#define VSO_ENC1_TIMER    (4U)
#define VSO_ENC1_A_PORT   VSO_GPIO_PORT_B
#define VSO_ENC1_A_PIN    (6U) /* TIM4_CH1 (AF2) */
#define VSO_ENC1_B_PORT   VSO_GPIO_PORT_B
#define VSO_ENC1_B_PIN    (7U) /* TIM4_CH2 (AF2) */
#define VSO_ENC1_TIMER_AF (2U)
#define VSO_ENC1_SW_PORT  VSO_GPIO_PORT_B
#define VSO_ENC1_SW_PIN   (8U) /* Active-low, internal pull-up */

/* Encoder 2: Volume + Mute Toggle (Contiguous Left Header) */
#define VSO_ENC2_TIMER    (3U)
#define VSO_ENC2_A_PORT   VSO_GPIO_PORT_B
#define VSO_ENC2_A_PIN    (4U) /* TIM3_CH1 (AF2) */
#define VSO_ENC2_B_PORT   VSO_GPIO_PORT_B
#define VSO_ENC2_B_PIN    (5U) /* TIM3_CH2 (AF2) */
#define VSO_ENC2_TIMER_AF (2U)
#define VSO_ENC2_SW_PORT  VSO_GPIO_PORT_B
#define VSO_ENC2_SW_PIN   (3U) /* Active-low, internal pull-up */

/* Host Serial Links: USB-C OTG FS CDC (PA11/PA12) + USART1 Debug */
#define VSO_USB_INSTANCE      VSO_USB_OTG_FS
#define VSO_USB_VID           (0x0483U) /* STMicroelectronics */
#define VSO_USB_PID           (0x5740U) /* Virtual COM Port */
#define VSO_USB_MANUFACTURER  "VMX Serial Observer"
#define VSO_USB_PRODUCT       "VSO Audio Controller"
#define VSO_USB_SERIAL_PREFIX "VSO-"
#define VSO_USB_PORT          VSO_GPIO_PORT_A
#define VSO_USB_DM_PIN        (11U)
#define VSO_USB_DP_PIN        (12U)
#define VSO_USB_AF            (10U)

#define VSO_UART_INSTANCE VSO_UART_1
#define VSO_UART_BAUDRATE (115200U)
#define VSO_UART_TX_PORT  VSO_GPIO_PORT_A
#define VSO_UART_TX_PIN   (9U)
#define VSO_UART_RX_PORT  VSO_GPIO_PORT_A
#define VSO_UART_RX_PIN   (10U)
#define VSO_UART_AF       (7U)

/* Onboard Status LED (Black Pill PC13, active-low) */
#define VSO_LED_PORT VSO_GPIO_PORT_C
#define VSO_LED_PIN  (13U)

/* DMA Stream Assignments (Zero Overlap on STM32F411CE) */
#define VSO_SPI_TX_DMA_CONTROLLER (2U)
#define VSO_SPI_TX_DMA_STREAM     (3U)
#define VSO_SPI_TX_DMA_CHANNEL    (3U)

/* NVIC Preemption Priorities (>= OS max syscall priority = 5) */
#define VSO_IRQ_PRIO_USB     (6U)
#define VSO_IRQ_PRIO_UART    (6U)
#define VSO_IRQ_PRIO_SPI_DMA (7U)
