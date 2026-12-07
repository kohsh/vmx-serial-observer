/**
 * @file board_config.c
 * @ingroup vso_client_firmware
 * @brief Immutable WeAct STM32F411CEU6 Black Pill board configuration descriptor.
 */
#include "board.h"
#include "board_pinout.h"

#include <vso/drivers/st7789.h>

#include <stddef.h>

static const vso_board_config_t kStm32F411BlackPillConfig = {
    .name             = VSO_BOARD_NAME,
    .boot_banner      = VSO_BOARD_BOOT_BANNER,
    .debug_uart_label = VSO_BOARD_DEBUG_UART_LABEL,

    .clock = {
        .pll_m             = VSO_CLK_PLL_M,
        .pll_n             = VSO_CLK_PLL_N,
        .pll_p             = VSO_CLK_PLL_P,
        .pll_q             = VSO_CLK_PLL_Q,
        .ahb_div           = VSO_CLK_AHB_DIV,
        .apb1_div          = VSO_CLK_APB1_DIV,
        .apb2_div          = VSO_CLK_APB2_DIV,
        .flash_wait_states = VSO_CLK_FLASH_WAIT_STATES,
        .voltage_scale     = VSO_CLK_VOLTAGE_SCALE
    },

    .led_gpio = {
        .port         = VSO_LED_PORT,
        .pin          = VSO_LED_PIN,
        .mode         = VSO_GPIO_MODE_OUTPUT_PP,
        .pull         = VSO_GPIO_PULL_NONE,
        .speed        = VSO_GPIO_SPEED_LOW,
        .initial_high = true
    },
    .led_active_low = true,

    .uart = {
        .uart        = VSO_UART_INSTANCE,
        .baudrate    = VSO_UART_BAUDRATE,
        .pin_tx      = { VSO_UART_TX_PORT, VSO_UART_TX_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_VERY_HIGH, VSO_UART_AF },
        .pin_rx      = { VSO_UART_RX_PORT, VSO_UART_RX_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_VERY_HIGH, VSO_UART_AF },
        .irq_prio    = VSO_IRQ_PRIO_UART,
        .rx_byte_cb  = NULL,
        .tx_empty_cb = NULL,
        .cb_ctx      = NULL
    },

    .enc_nav_timer = {
        .timer_id  = VSO_ENC1_TIMER,
        .ic_filter = 6u,
        .pin_a     = { VSO_ENC1_A_PORT, VSO_ENC1_A_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC1_TIMER_AF },
        .pin_b     = { VSO_ENC1_B_PORT, VSO_ENC1_B_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC1_TIMER_AF }
    },
    .enc_nav_button = {
        .port         = VSO_ENC1_SW_PORT,
        .pin          = VSO_ENC1_SW_PIN,
        .mode         = VSO_GPIO_MODE_INPUT,
        .pull         = VSO_GPIO_PULL_UP,
        .speed        = VSO_GPIO_SPEED_LOW,
        .initial_high = true
    },
    .enc_nav_active_low = true,

    .enc_vol_timer = {
        .timer_id  = VSO_ENC2_TIMER,
        .ic_filter = 6u,
        .pin_a     = { VSO_ENC2_A_PORT, VSO_ENC2_A_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC2_TIMER_AF },
        .pin_b     = { VSO_ENC2_B_PORT, VSO_ENC2_B_PIN, VSO_GPIO_PULL_UP, VSO_GPIO_SPEED_LOW, VSO_ENC2_TIMER_AF }
    },
    .enc_vol_button = {
        .port         = VSO_ENC2_SW_PORT,
        .pin          = VSO_ENC2_SW_PIN,
        .mode         = VSO_GPIO_MODE_INPUT,
        .pull         = VSO_GPIO_PULL_UP,
        .speed        = VSO_GPIO_SPEED_LOW,
        .initial_high = true
    },
    .enc_vol_active_low = true,

    .usb_pcd = {
        .usb       = VSO_USB_INSTANCE,
        .pin_dm    = { VSO_USB_PORT, VSO_USB_DM_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_USB_AF },
        .pin_dp    = { VSO_USB_PORT, VSO_USB_DP_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_USB_AF },
        .irq_prio  = VSO_IRQ_PRIO_USB,
        .callbacks = NULL,
        .cb_ctx    = NULL
    },
    .usb_vid           = VSO_USB_VID,
    .usb_pid           = VSO_USB_PID,
    .usb_manufacturer  = VSO_USB_MANUFACTURER,
    .usb_product       = VSO_USB_PRODUCT,
    .usb_serial_prefix = VSO_USB_SERIAL_PREFIX,

    .backlight_pwm = {
        .timer_id  = VSO_LCD_BL_TIMER,
        .channel   = VSO_LCD_BL_CHANNEL,
        .prescaler = VSO_LCD_BL_PRESCALER,
        .period    = VSO_LCD_BL_PERIOD,
        .pin       = { VSO_LCD_BL_PORT, VSO_LCD_BL_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_LOW, VSO_LCD_BL_AF }
    },
    .backlight_max_cmp    = VSO_LCD_BL_MAX_COMPARE,
    .backlight_active_low = false,

    .lcd_cs = {
        .port         = VSO_LCD_CS_PORT,
        .pin          = VSO_LCD_CS_PIN,
        .mode         = VSO_GPIO_MODE_OUTPUT_PP,
        .pull         = VSO_GPIO_PULL_NONE,
        .speed        = VSO_GPIO_SPEED_HIGH,
        .initial_high = true
    },
    .lcd_dc = {
        .port         = VSO_LCD_DC_PORT,
        .pin          = VSO_LCD_DC_PIN,
        .mode         = VSO_GPIO_MODE_OUTPUT_PP,
        .pull         = VSO_GPIO_PULL_NONE,
        .speed        = VSO_GPIO_SPEED_HIGH,
        .initial_high = true
    },
    .lcd_rst = {
        .port         = VSO_LCD_RST_PORT,
        .pin          = VSO_LCD_RST_PIN,
        .mode         = VSO_GPIO_MODE_OUTPUT_PP,
        .pull         = VSO_GPIO_PULL_NONE,
        .speed        = VSO_GPIO_SPEED_HIGH,
        .initial_high = true
    },
    .lcd_spi = {
        .spi       = VSO_LCD_SPI,
        .prescaler = VSO_LCD_SPI_PRESCALER,
        .pin_sck   = { VSO_LCD_SCK_PORT,  VSO_LCD_SCK_PIN,  VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_LCD_SPI_AF },
        .pin_mosi  = { VSO_LCD_MOSI_PORT, VSO_LCD_MOSI_PIN, VSO_GPIO_PULL_NONE, VSO_GPIO_SPEED_VERY_HIGH, VSO_LCD_SPI_AF },
        .dma_tx    = {
            .enabled    = true,
            .controller = VSO_SPI_TX_DMA_CONTROLLER,
            .stream     = VSO_SPI_TX_DMA_STREAM,
            .channel    = VSO_SPI_TX_DMA_CHANNEL,
            .irq_prio   = VSO_IRQ_PRIO_SPI_DMA
        },
        .tx_cplt_cb  = NULL,
        .tx_cplt_ctx = NULL
    },
    .lcd_madctl = VSO_ST7789_MADCTL_LANDSCAPE,
    .lcd_colmod = VSO_ST7789_COLMOD_RGB565
};

const vso_board_config_t *vso_board_get_config(void)
{
    return &kStm32F411BlackPillConfig;
}
