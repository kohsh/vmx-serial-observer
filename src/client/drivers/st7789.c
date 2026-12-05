/**
 * @file st7789.c
 * @brief ST7789VW SPI1 + DMA2 display driver for the GMT020-02 2.0" 320x240 IPS TFT.
 */
#include "st7789.h"
#include "board_pinout.h"

#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>

/* ==== ST7789VW Command Definitions ======================================= */
#define ST7789_CMD_SWRESET  (0x01u)
#define ST7789_CMD_SLPOUT   (0x11u)
#define ST7789_CMD_NORON    (0x13u)
#define ST7789_CMD_INVON    (0x21u)
#define ST7789_CMD_DISPON   (0x29u)
#define ST7789_CMD_CASET    (0x2Au)
#define ST7789_CMD_RASET    (0x2Bu)
#define ST7789_CMD_RAMWR    (0x2Cu)
#define ST7789_CMD_MADCTL   (0x36u)
#define ST7789_CMD_COLMOD   (0x3Au)

/* Horizontal 320x240 landscape (header on right, FPC on left): MY (0x80) | MV (0x20), RGB order (0x00). */
#define ST7789_MADCTL_LANDSCAPE  (0xA0u)
#define ST7789_COLMOD_RGB565     (0x55u)

/* ==== Globals & State ==================================================== */

SPI_HandleTypeDef g_vsoSpi      = { 0 };
DMA_HandleTypeDef g_vsoSpiTxDma = { 0 };

static SemaphoreHandle_t s_dmaDoneSem = NULL;
static volatile bool     s_dmaBusy    = false;

/* ==== Internal Helpers =================================================== */

static void delay_ms(uint32_t ms)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
    else
    {
        HAL_Delay(ms);
    }
}

static inline void cs_low(void)
{
    HAL_GPIO_WritePin(VSO_LCD_CS_PORT, VSO_LCD_CS_PIN, GPIO_PIN_RESET);
}

static inline void cs_high(void)
{
    HAL_GPIO_WritePin(VSO_LCD_CS_PORT, VSO_LCD_CS_PIN, GPIO_PIN_SET);
}

static inline void dc_cmd(void)
{
    HAL_GPIO_WritePin(VSO_LCD_DC_PORT, VSO_LCD_DC_PIN, GPIO_PIN_RESET);
}

static inline void dc_data(void)
{
    HAL_GPIO_WritePin(VSO_LCD_DC_PORT, VSO_LCD_DC_PIN, GPIO_PIN_SET);
}

static void write_cmd_only(uint8_t cmd)
{
    cs_low();
    dc_cmd();
    (void)HAL_SPI_Transmit(&g_vsoSpi, &cmd, 1u, 100u);
    cs_high();
}

static void write_cmd_data(uint8_t cmd, const uint8_t *data, uint16_t len)
{
    cs_low();
    dc_cmd();
    (void)HAL_SPI_Transmit(&g_vsoSpi, &cmd, 1u, 100u);
    if (data != NULL && len > 0u)
    {
        dc_data();
        (void)HAL_SPI_Transmit(&g_vsoSpi, (uint8_t *)data, len, 100u);
    }
    cs_high();
}

static void set_address_window_cs_held(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t caset[4] = {
        (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xFFu),
        (uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFFu)
    };
    uint8_t raset[4] = {
        (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFFu),
        (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFFu)
    };
    uint8_t cmd;

    cs_low();

    cmd = ST7789_CMD_CASET;
    dc_cmd();
    (void)HAL_SPI_Transmit(&g_vsoSpi, &cmd, 1u, 100u);
    dc_data();
    (void)HAL_SPI_Transmit(&g_vsoSpi, caset, 4u, 100u);

    cmd = ST7789_CMD_RASET;
    dc_cmd();
    (void)HAL_SPI_Transmit(&g_vsoSpi, &cmd, 1u, 100u);
    dc_data();
    (void)HAL_SPI_Transmit(&g_vsoSpi, raset, 4u, 100u);

    cmd = ST7789_CMD_RAMWR;
    dc_cmd();
    (void)HAL_SPI_Transmit(&g_vsoSpi, &cmd, 1u, 100u);

    dc_data();
}

/* ==== Public Functions =================================================== */

bool vso_st7789_init(void)
{
    if (s_dmaDoneSem == NULL)
    {
        s_dmaDoneSem = xSemaphoreCreateBinary();
        if (s_dmaDoneSem == NULL)
        {
            return false;
        }
        (void)xSemaphoreGive(s_dmaDoneSem);
    }
    s_dmaBusy = false;

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* Control pins: CS (PA2), DC (PA3), RST (PA4). */
    GPIO_InitTypeDef gpio = { 0 };
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;

    gpio.Pin = VSO_LCD_CS_PIN;
    HAL_GPIO_Init(VSO_LCD_CS_PORT, &gpio);
    cs_high();

    gpio.Pin = VSO_LCD_DC_PIN;
    HAL_GPIO_Init(VSO_LCD_DC_PORT, &gpio);
    dc_data();

    gpio.Pin = VSO_LCD_RST_PIN;
    HAL_GPIO_Init(VSO_LCD_RST_PORT, &gpio);

    /* SPI1 @ 24 MHz (APB2 96 MHz / 4), Mode 0, 8-bit TX-only master. */
    g_vsoSpi.Instance               = VSO_LCD_SPI;
    g_vsoSpi.Init.Mode              = SPI_MODE_MASTER;
    g_vsoSpi.Init.Direction         = SPI_DIRECTION_2LINES;
    g_vsoSpi.Init.DataSize          = SPI_DATASIZE_8BIT;
    g_vsoSpi.Init.CLKPolarity       = SPI_POLARITY_LOW;
    g_vsoSpi.Init.CLKPhase          = SPI_PHASE_1EDGE;
    g_vsoSpi.Init.NSS               = SPI_NSS_SOFT;
    g_vsoSpi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_4;
    g_vsoSpi.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    g_vsoSpi.Init.TIMode            = SPI_TIMODE_DISABLE;
    g_vsoSpi.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    g_vsoSpi.Init.CRCPolynomial     = 10u;

    if (HAL_SPI_Init(&g_vsoSpi) != HAL_OK)
    {
        return false;
    }

    /* Hardware reset pulse. */
    HAL_GPIO_WritePin(VSO_LCD_RST_PORT, VSO_LCD_RST_PIN, GPIO_PIN_RESET);
    delay_ms(20u);
    HAL_GPIO_WritePin(VSO_LCD_RST_PORT, VSO_LCD_RST_PIN, GPIO_PIN_SET);
    delay_ms(120u);

    /* ST7789VW initialization sequence for GMT020-02 IPS 320x240 landscape. */
    write_cmd_only(ST7789_CMD_SWRESET);
    delay_ms(120u);

    write_cmd_only(ST7789_CMD_SLPOUT);
    delay_ms(120u);

    uint8_t colmod = ST7789_COLMOD_RGB565;
    write_cmd_data(ST7789_CMD_COLMOD, &colmod, 1u);

    uint8_t madctl = ST7789_MADCTL_LANDSCAPE;
    write_cmd_data(ST7789_CMD_MADCTL, &madctl, 1u);

    write_cmd_only(ST7789_CMD_INVON);
    write_cmd_only(ST7789_CMD_NORON);
    write_cmd_only(ST7789_CMD_DISPON);
    delay_ms(20u);

    return true;
}

void vso_st7789_wait_idle(void)
{
    if (s_dmaBusy && s_dmaDoneSem != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        (void)xSemaphoreTake(s_dmaDoneSem, pdMS_TO_TICKS(500u));
        s_dmaBusy = false;
        (void)xSemaphoreGive(s_dmaDoneSem);
    }
}

void vso_st7789_flush_rect(
    uint16_t  x0,
    uint16_t  y0,
    uint16_t  x1,
    uint16_t  y1,
    uint16_t *pixels)
{
    if (pixels == NULL || x1 < x0 || y1 < y0)
    {
        return;
    }

    uint32_t pixel_count = (uint32_t)(x1 - x0 + 1u) * (uint32_t)(y1 - y0 + 1u);
    uint32_t byte_count  = pixel_count * 2u;

    /* Wait for previous DMA strip to finish before mutating SPI bus state. */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        (void)xSemaphoreTake(s_dmaDoneSem, pdMS_TO_TICKS(500u));
    }

    /* Byte-swap native RGB565 into big-endian SPI wire order using __REV16 (2 px / cycle). */
    uint32_t *p32   = (uint32_t *)pixels;
    uint32_t  pairs = pixel_count / 2u;
    for (uint32_t i = 0u; i < pairs; ++i)
    {
        p32[i] = __REV16(p32[i]);
    }
    if ((pixel_count & 1u) != 0u)
    {
        uint16_t last = pixels[pixel_count - 1u];
        pixels[pixel_count - 1u] = (uint16_t)((last >> 8) | (last << 8));
    }

    set_address_window_cs_held(x0, y0, x1, y1);

    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && byte_count <= 0xFFFFu)
    {
        s_dmaBusy = true;
        if (HAL_SPI_Transmit_DMA(&g_vsoSpi, (uint8_t *)pixels, (uint16_t)byte_count) != HAL_OK)
        {
            s_dmaBusy = false;
            (void)HAL_SPI_Transmit(&g_vsoSpi, (uint8_t *)pixels, (uint16_t)byte_count, 500u);
            cs_high();
            (void)xSemaphoreGive(s_dmaDoneSem);
        }
    }
    else
    {
        (void)HAL_SPI_Transmit(&g_vsoSpi, (uint8_t *)pixels, (uint16_t)byte_count, 500u);
        cs_high();
        if (s_dmaDoneSem != NULL)
        {
            (void)xSemaphoreGive(s_dmaDoneSem);
        }
    }
}

void vso_st7789_on_tx_cplt_isr(void)
{
    cs_high();
    s_dmaBusy = false;
    BaseType_t woken = pdFALSE;
    if (s_dmaDoneSem != NULL)
    {
        (void)xSemaphoreGiveFromISR(s_dmaDoneSem, &woken);
    }
    portYIELD_FROM_ISR(woken);
}
