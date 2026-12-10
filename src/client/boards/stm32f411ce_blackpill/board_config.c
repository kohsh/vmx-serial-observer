/**
 * @file board_config.c
 * @ingroup vso_client_firmware
 * @brief Immutable WeAct STM32F411CEU6 Black Pill board configuration
 *        descriptor.
 */

/* ==== Application Includes ================================================ */
#include "board.h"
#include "board_pinout.h"

/* ==== Library Includes ==================================================== */
#include <vso/drivers/display_types.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Constants ==================================================== */

static const vsoBoardConfig_t kStm32F411BlackPillConfig = {
    .pName           = VSO_BOARD_NAME,
    .pBootBanner     = VSO_BOARD_BOOT_BANNER,
    .pDebugUartLabel = VSO_BOARD_DEBUG_UART_LABEL,

    .clock =
        {
            .pllM            = VSO_CLK_PLL_M,
            .pllN            = VSO_CLK_PLL_N,
            .pllP            = VSO_CLK_PLL_P,
            .pllQ            = VSO_CLK_PLL_Q,
            .ahbDiv          = VSO_CLK_AHB_DIV,
            .apb1Div         = VSO_CLK_APB1_DIV,
            .apb2Div         = VSO_CLK_APB2_DIV,
            .flashWaitStates = VSO_CLK_FLASH_WAIT_STATES,
            .voltageScale    = VSO_CLK_VOLTAGE_SCALE,
        },
    .timebase =
        {
            .timerId = VSO_TIMEBASE_TIMER,
            .tickHz  = VSO_TIMEBASE_TICK_HZ,
        },

    .ledGpio =
        {
            .port         = VSO_LED_PORT,
            .pin          = VSO_LED_PIN,
            .mode         = VSO_GPIO_MODE_OUTPUT_PP,
            .pull         = VSO_GPIO_PULL_NONE,
            .speed        = VSO_GPIO_SPEED_LOW,
            .bInitialHigh = true,
        },
    .bLedActiveLow = true,

    .uart =
        {
            .uart     = VSO_UART_INSTANCE,
            .baudrate = VSO_UART_BAUDRATE,
            .pinTx =
                {
                    VSO_UART_TX_PORT,
                    VSO_UART_TX_PIN,
                    VSO_GPIO_PULL_UP,
                    VSO_GPIO_SPEED_VERY_HIGH,
                    VSO_UART_AF,
                },
            .pinRx =
                {
                    VSO_UART_RX_PORT,
                    VSO_UART_RX_PIN,
                    VSO_GPIO_PULL_UP,
                    VSO_GPIO_SPEED_VERY_HIGH,
                    VSO_UART_AF,
                },
            .irqPrio   = VSO_IRQ_PRIO_UART,
            .rxByteCb  = NULL,
            .txEmptyCb = NULL,
            .pCbCtx    = NULL,
        },

    .encNavTimer =
        {
            .timerId  = VSO_ENC1_TIMER,
            .icFilter = 6U,
            .pinA =
                {
                    VSO_ENC1_A_PORT,
                    VSO_ENC1_A_PIN,
                    VSO_GPIO_PULL_UP,
                    VSO_GPIO_SPEED_LOW,
                    VSO_ENC1_TIMER_AF,
                },
            .pinB =
                {
                    VSO_ENC1_B_PORT,
                    VSO_ENC1_B_PIN,
                    VSO_GPIO_PULL_UP,
                    VSO_GPIO_SPEED_LOW,
                    VSO_ENC1_TIMER_AF,
                },
        },
    .encNavButton =
        {
            .port         = VSO_ENC1_SW_PORT,
            .pin          = VSO_ENC1_SW_PIN,
            .mode         = VSO_GPIO_MODE_INPUT,
            .pull         = VSO_GPIO_PULL_UP,
            .speed        = VSO_GPIO_SPEED_LOW,
            .bInitialHigh = true,
        },
    .bEncNavActiveLow = true,

    .encVolTimer =
        {
            .timerId  = VSO_ENC2_TIMER,
            .icFilter = 6U,
            .pinA =
                {
                    VSO_ENC2_A_PORT,
                    VSO_ENC2_A_PIN,
                    VSO_GPIO_PULL_UP,
                    VSO_GPIO_SPEED_LOW,
                    VSO_ENC2_TIMER_AF,
                },
            .pinB =
                {
                    VSO_ENC2_B_PORT,
                    VSO_ENC2_B_PIN,
                    VSO_GPIO_PULL_UP,
                    VSO_GPIO_SPEED_LOW,
                    VSO_ENC2_TIMER_AF,
                },
        },
    .encVolButton =
        {
            .port         = VSO_ENC2_SW_PORT,
            .pin          = VSO_ENC2_SW_PIN,
            .mode         = VSO_GPIO_MODE_INPUT,
            .pull         = VSO_GPIO_PULL_UP,
            .speed        = VSO_GPIO_SPEED_LOW,
            .bInitialHigh = true,
        },
    .bEncVolActiveLow = true,

    .usbPcd =
        {
            .usb = VSO_USB_INSTANCE,
            .pinDm =
                {
                    VSO_USB_PORT,
                    VSO_USB_DM_PIN,
                    VSO_GPIO_PULL_NONE,
                    VSO_GPIO_SPEED_VERY_HIGH,
                    VSO_USB_AF,
                },
            .pinDp =
                {
                    VSO_USB_PORT,
                    VSO_USB_DP_PIN,
                    VSO_GPIO_PULL_NONE,
                    VSO_GPIO_SPEED_VERY_HIGH,
                    VSO_USB_AF,
                },
            .irqPrio    = VSO_IRQ_PRIO_USB,
            .pCallbacks = NULL,
            .pCbCtx     = NULL,
        },
    .usbVid           = VSO_USB_VID,
    .usbPid           = VSO_USB_PID,
    .pUsbManufacturer = VSO_USB_MANUFACTURER,
    .pUsbProduct      = VSO_USB_PRODUCT,
    .pUsbSerialPrefix = VSO_USB_SERIAL_PREFIX,

    .backlightPwm =
        {
            .timerId   = VSO_LCD_BL_TIMER,
            .channel   = VSO_LCD_BL_CHANNEL,
            .prescaler = VSO_LCD_BL_PRESCALER,
            .period    = VSO_LCD_BL_PERIOD,
            .pin =
                {
                    VSO_LCD_BL_PORT,
                    VSO_LCD_BL_PIN,
                    VSO_GPIO_PULL_NONE,
                    VSO_GPIO_SPEED_LOW,
                    VSO_LCD_BL_AF,
                },
        },
    .backlightMaxCmp     = VSO_LCD_BL_MAX_COMPARE,
    .bBacklightActiveLow = false,

    .lcdCs =
        {
            .port         = VSO_LCD_CS_PORT,
            .pin          = VSO_LCD_CS_PIN,
            .mode         = VSO_GPIO_MODE_OUTPUT_PP,
            .pull         = VSO_GPIO_PULL_NONE,
            .speed        = VSO_GPIO_SPEED_HIGH,
            .bInitialHigh = true,
        },
    .lcdDc =
        {
            .port         = VSO_LCD_DC_PORT,
            .pin          = VSO_LCD_DC_PIN,
            .mode         = VSO_GPIO_MODE_OUTPUT_PP,
            .pull         = VSO_GPIO_PULL_NONE,
            .speed        = VSO_GPIO_SPEED_HIGH,
            .bInitialHigh = true,
        },
    .lcdRst =
        {
            .port         = VSO_LCD_RST_PORT,
            .pin          = VSO_LCD_RST_PIN,
            .mode         = VSO_GPIO_MODE_OUTPUT_PP,
            .pull         = VSO_GPIO_PULL_NONE,
            .speed        = VSO_GPIO_SPEED_HIGH,
            .bInitialHigh = true,
        },
    .lcdSpi =
        {
            .spi       = VSO_LCD_SPI,
            .prescaler = VSO_LCD_SPI_PRESCALER,
            .pinSck =
                {
                    VSO_LCD_SCK_PORT,
                    VSO_LCD_SCK_PIN,
                    VSO_GPIO_PULL_NONE,
                    VSO_GPIO_SPEED_VERY_HIGH,
                    VSO_LCD_SPI_AF,
                },
            .pinMosi =
                {
                    VSO_LCD_MOSI_PORT,
                    VSO_LCD_MOSI_PIN,
                    VSO_GPIO_PULL_NONE,
                    VSO_GPIO_SPEED_VERY_HIGH,
                    VSO_LCD_SPI_AF,
                },
            .dmaTx =
                {
                    .bEnabled   = true,
                    .controller = VSO_SPI_TX_DMA_CONTROLLER,
                    .stream     = VSO_SPI_TX_DMA_STREAM,
                    .channel    = VSO_SPI_TX_DMA_CHANNEL,
                    .irqPrio    = VSO_IRQ_PRIO_SPI_DMA,
                },
            .txCpltCb   = NULL,
            .pTxCpltCtx = NULL,
        },
    /* GMT020-02 is mounted rotated 180 degrees from its natural landscape. */
    .lcdOrientation = VSO_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED,
    .lcdPixelFormat = VSO_DISPLAY_PIXEL_FORMAT_RGB565,
};

/* ==== Public Function Implementations ===================================== */

const vsoBoardConfig_t *
vsoBoardGetConfig
(
    void
)
{
    return &kStm32F411BlackPillConfig;
}
