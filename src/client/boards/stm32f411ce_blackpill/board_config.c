/**
 * @file board_config.c
 * @ingroup vmxdeck_client_firmware
 * @brief Immutable WeAct STM32F411CEU6 Black Pill board configuration
 *        descriptor.
 *
 * Pin assignments are conflict-free: SWD (PA13/PA14), USB-C OTG FS
 * (PA11/PA12), onboard LED (PC13), onboard KEY button (PA0), BOOT1 (PB2) and
 * the HSE/LSE crystals are all left untouched. See `docs/wiring_diagram.svg`
 * for the full visual schematic.
 *
 * | Function                 | Pin(s)                  | Peripheral          |
 * | :----------------------- | :---------------------- | :------------------ |
 * | LCD MOSI / SCK           | PA7 / PA5 (AF5)         | SPI1, TX on DMA2 S3 |
 * | LCD RST / DC / CS        | PA4 / PA3 / PA2         | GPIO                |
 * | LCD backlight            | PA1 (AF1)               | TIM2_CH2 PWM        |
 * | Encoder 1 (nav/mode) A/B | PB6 / PB7 (AF2)         | TIM4 quadrature     |
 * | Encoder 1 switch         | PB8 (active-low)        | GPIO                |
 * | Encoder 2 (vol/mute) A/B | PB4 / PB5 (AF2)         | TIM3 quadrature     |
 * | Encoder 2 switch         | PB3 (active-low)        | GPIO                |
 * | USB-C CDC DM / DP        | PA11 / PA12 (AF10)      | OTG FS              |
 * | Debug UART TX / RX       | PA9 / PA10 (AF7)        | USART1 115200 8N1   |
 * | Status LED               | PC13 (active-low)       | GPIO                |
 */

/* ==== Application Includes ================================================ */
#include "board.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/drivers/display_types.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Constants ==================================================== */

static const vmxDeckBoardConfig_t kStm32F411BlackPillConfig = {
    .pName           = "STM32F411CE",
    .pBootBanner     = "STM32F411CE boot (96 MHz, RTOS)",
    .pDebugUartLabel = "USART1 115200",

    /* 25 MHz HSE -> PLL -> 96 MHz SYSCLK; 48 MHz APB1 and USB (PLLQ). */
    .clock =
        {
            .pllM            = 25U,
            .pllN            = 192U,
            .pllP            = 2U,
            .pllQ            = 4U,
            .ahbDiv          = 1U,
            .apb1Div         = 2U,
            .apb2Div         = 1U,
            .flashWaitStates = 3U,
            .voltageScale    = 1U,
        },
    .timebase =
        {
            .timerId = 11U, /* TIM11 dedicated HAL tick */
            .tickHz  = 1000U,
        },

    .ledGpio =
        {
            .port         = VMXDECK_GPIO_PORT_C,
            .pin          = 13U, /* PC13 onboard LED */
            .mode         = VMXDECK_GPIO_MODE_OUTPUT_PP,
            .pull         = VMXDECK_GPIO_PULL_NONE,
            .speed        = VMXDECK_GPIO_SPEED_LOW,
            .bInitialHigh = true,
        },
    .bLedActiveLow = true,

    .uart =
        {
            .uart     = VMXDECK_UART_1,
            .baudrate = 115200U,
            .pinTx =
                {
                    .port      = VMXDECK_GPIO_PORT_A,
                    .pin       = 9U, /* PA9: USART1_TX */
                    .pull      = VMXDECK_GPIO_PULL_UP,
                    .speed     = VMXDECK_GPIO_SPEED_VERY_HIGH,
                    .alternate = 7U,
                },
            .pinRx =
                {
                    .port      = VMXDECK_GPIO_PORT_A,
                    .pin       = 10U, /* PA10: USART1_RX */
                    .pull      = VMXDECK_GPIO_PULL_UP,
                    .speed     = VMXDECK_GPIO_SPEED_VERY_HIGH,
                    .alternate = 7U,
                },
            .irqPrio   = 6U, /* >= OS max syscall priority (5) */
            .rxByteCb  = NULL,
            .txEmptyCb = NULL,
            .pCbCtx    = NULL,
        },

    .encNavTimer =
        {
            .timerId  = 4U, /* TIM4: Encoder 1 (nav / mode) */
            .icFilter = 6U,
            .pinA =
                {
                    .port      = VMXDECK_GPIO_PORT_B,
                    .pin       = 6U, /* PB6: TIM4_CH1 */
                    .pull      = VMXDECK_GPIO_PULL_UP,
                    .speed     = VMXDECK_GPIO_SPEED_LOW,
                    .alternate = 2U,
                },
            .pinB =
                {
                    .port      = VMXDECK_GPIO_PORT_B,
                    .pin       = 7U, /* PB7: TIM4_CH2 */
                    .pull      = VMXDECK_GPIO_PULL_UP,
                    .speed     = VMXDECK_GPIO_SPEED_LOW,
                    .alternate = 2U,
                },
        },
    .encNavButton =
        {
            .port         = VMXDECK_GPIO_PORT_B,
            .pin          = 8U, /* PB8: Encoder 1 switch, internal pull-up */
            .mode         = VMXDECK_GPIO_MODE_INPUT,
            .pull         = VMXDECK_GPIO_PULL_UP,
            .speed        = VMXDECK_GPIO_SPEED_LOW,
            .bInitialHigh = true,
        },
    .bEncNavActiveLow = true,

    .encVolTimer =
        {
            .timerId  = 3U, /* TIM3: Encoder 2 (volume / mute) */
            .icFilter = 6U,
            .pinA =
                {
                    .port      = VMXDECK_GPIO_PORT_B,
                    .pin       = 4U, /* PB4: TIM3_CH1 */
                    .pull      = VMXDECK_GPIO_PULL_UP,
                    .speed     = VMXDECK_GPIO_SPEED_LOW,
                    .alternate = 2U,
                },
            .pinB =
                {
                    .port      = VMXDECK_GPIO_PORT_B,
                    .pin       = 5U, /* PB5: TIM3_CH2 */
                    .pull      = VMXDECK_GPIO_PULL_UP,
                    .speed     = VMXDECK_GPIO_SPEED_LOW,
                    .alternate = 2U,
                },
        },
    .encVolButton =
        {
            .port         = VMXDECK_GPIO_PORT_B,
            .pin          = 3U, /* PB3: Encoder 2 switch, internal pull-up */
            .mode         = VMXDECK_GPIO_MODE_INPUT,
            .pull         = VMXDECK_GPIO_PULL_UP,
            .speed        = VMXDECK_GPIO_SPEED_LOW,
            .bInitialHigh = true,
        },
    .bEncVolActiveLow = true,

    .usbPcd =
        {
            .usb = VMXDECK_USB_OTG_FS,
            .pinDm =
                {
                    .port      = VMXDECK_GPIO_PORT_A,
                    .pin       = 11U, /* PA11: OTG_FS_DM */
                    .pull      = VMXDECK_GPIO_PULL_NONE,
                    .speed     = VMXDECK_GPIO_SPEED_VERY_HIGH,
                    .alternate = 10U,
                },
            .pinDp =
                {
                    .port      = VMXDECK_GPIO_PORT_A,
                    .pin       = 12U, /* PA12: OTG_FS_DP */
                    .pull      = VMXDECK_GPIO_PULL_NONE,
                    .speed     = VMXDECK_GPIO_SPEED_VERY_HIGH,
                    .alternate = 10U,
                },
            .irqPrio    = 6U,
            .pCallbacks = NULL,
            .pCbCtx     = NULL,
        },
    .usbVid = 0x0483U, /* STMicroelectronics */
    .usbPid = 0x5740U, /* ST Virtual COM Port */

    .backlightPwm =
        {
            .timerId   = 2U, /* TIM2_CH2: LCD backlight */
            .channel   = VMXDECK_PWM_CH_2,
            .prescaler = 47U, /* 96 MHz / (47 + 1) = 2 MHz */
            .period    = 99U, /* 2 MHz / (99 + 1) = 20 kHz PWM */
            .pin =
                {
                    .port      = VMXDECK_GPIO_PORT_A,
                    .pin       = 1U, /* PA1: TIM2_CH2 */
                    .pull      = VMXDECK_GPIO_PULL_NONE,
                    .speed     = VMXDECK_GPIO_SPEED_LOW,
                    .alternate = 1U,
                },
        },
    .backlightMaxCmp     = 100U,
    .bBacklightActiveLow = false,

    .lcdCs =
        {
            .port         = VMXDECK_GPIO_PORT_A,
            .pin          = 2U, /* PA2: LCD CS */
            .mode         = VMXDECK_GPIO_MODE_OUTPUT_PP,
            .pull         = VMXDECK_GPIO_PULL_NONE,
            .speed        = VMXDECK_GPIO_SPEED_HIGH,
            .bInitialHigh = true,
        },
    .lcdDc =
        {
            .port         = VMXDECK_GPIO_PORT_A,
            .pin          = 3U, /* PA3: LCD DC */
            .mode         = VMXDECK_GPIO_MODE_OUTPUT_PP,
            .pull         = VMXDECK_GPIO_PULL_NONE,
            .speed        = VMXDECK_GPIO_SPEED_HIGH,
            .bInitialHigh = true,
        },
    .lcdRst =
        {
            .port         = VMXDECK_GPIO_PORT_A,
            .pin          = 4U, /* PA4: LCD RST */
            .mode         = VMXDECK_GPIO_MODE_OUTPUT_PP,
            .pull         = VMXDECK_GPIO_PULL_NONE,
            .speed        = VMXDECK_GPIO_SPEED_HIGH,
            .bInitialHigh = true,
        },
    .lcdSpi =
        {
            .spi       = VMXDECK_SPI_1,
            .prescaler = VMXDECK_SPI_PRESCALER_4,
            .pinSck =
                {
                    .port      = VMXDECK_GPIO_PORT_A,
                    .pin       = 5U, /* PA5: SPI1_SCK */
                    .pull      = VMXDECK_GPIO_PULL_NONE,
                    .speed     = VMXDECK_GPIO_SPEED_VERY_HIGH,
                    .alternate = 5U,
                },
            .pinMosi =
                {
                    .port      = VMXDECK_GPIO_PORT_A,
                    .pin       = 7U, /* PA7: SPI1_MOSI */
                    .pull      = VMXDECK_GPIO_PULL_NONE,
                    .speed     = VMXDECK_GPIO_SPEED_VERY_HIGH,
                    .alternate = 5U,
                },
            .dmaTx =
                {
                    .bEnabled   = true,
                    .controller = 2U, /* DMA2 Stream 3 Channel 3 = SPI1_TX */
                    .stream     = 3U,
                    .channel    = 3U,
                    .irqPrio    = 7U,
                },
            .txCpltCb   = NULL,
            .pTxCpltCtx = NULL,
        },
    /* GMT020-02 is mounted rotated 180 degrees from its natural landscape. */
    .lcdOrientation = VMXDECK_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED,
    .lcdPixelFormat = VMXDECK_DISPLAY_PIXEL_FORMAT_RGB565,
};

/* ==== Public Function Implementations ===================================== */

const vmxDeckBoardConfig_t *
vmxDeckBoardGetConfig
(
    void
)
{
    return &kStm32F411BlackPillConfig;
}
