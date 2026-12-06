/**
 * @file hal_spi.c
 * @brief STM32F4 SPI master + TX DMA HAL adapter implementation (zero globals).
 */
#include "hal_spi.h"

#include <stddef.h>
#include <string.h>

_Static_assert(offsetof(vso_stm32_spi_t, hspi) == 0u,
               "vso_stm32_spi_t.hspi must be the first struct member");

static bool stm32_spi_transmit(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms)
{
    vso_stm32_spi_t *hw = (vso_stm32_spi_t *)ctx;
    if (hw == NULL || hw->hspi.Instance == NULL || data == NULL || len == 0u)
    {
        return false;
    }
    return HAL_SPI_Transmit(&hw->hspi, (uint8_t *)(uintptr_t)data, len, timeout_ms) == HAL_OK;
}

static bool stm32_spi_transmit_dma(void *ctx, const uint8_t *data, uint16_t len)
{
    vso_stm32_spi_t *hw = (vso_stm32_spi_t *)ctx;
    if (hw == NULL || !hw->has_dma || hw->hspi.Instance == NULL || data == NULL || len == 0u)
    {
        return false;
    }
    return HAL_SPI_Transmit_DMA(&hw->hspi, (uint8_t *)(uintptr_t)data, len) == HAL_OK;
}

static const vso_hal_spi_ops_t kStm32SpiOps = {
    .transmit     = stm32_spi_transmit,
    .transmit_dma = stm32_spi_transmit_dma
};

bool vso_stm32_spi_init(vso_stm32_spi_t *hw, const vso_stm32_spi_config_t *cfg)
{
    if (hw == NULL || cfg == NULL || cfg->instance == NULL)
    {
        return false;
    }

    memset(hw, 0, sizeof(*hw));
    hw->tx_cplt_cb  = cfg->tx_cplt_cb;
    hw->tx_cplt_ctx = cfg->tx_cplt_ctx;

    vso_stm32_enable_spi_clk(cfg->instance);
    vso_stm32_init_af_pin(&cfg->pin_sck);
    vso_stm32_init_af_pin(&cfg->pin_mosi);

    if (cfg->dma_tx_stream != NULL)
    {
        vso_stm32_enable_dma_clk(cfg->dma_tx_stream);

        hw->hdma_tx.Instance                 = cfg->dma_tx_stream;
        hw->hdma_tx.Init.Channel             = cfg->dma_tx_channel;
        hw->hdma_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
        hw->hdma_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
        hw->hdma_tx.Init.MemInc              = DMA_MINC_ENABLE;
        hw->hdma_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        hw->hdma_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
        hw->hdma_tx.Init.Mode                = DMA_NORMAL;
        hw->hdma_tx.Init.Priority            = DMA_PRIORITY_MEDIUM;
        hw->hdma_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;

        if (HAL_DMA_Init(&hw->hdma_tx) != HAL_OK)
        {
            return false;
        }
        __HAL_LINKDMA(&hw->hspi, hdmatx, hw->hdma_tx);

        HAL_NVIC_SetPriority(cfg->dma_tx_irqn, cfg->dma_tx_irq_prio, 0u);
        HAL_NVIC_EnableIRQ(cfg->dma_tx_irqn);
        hw->has_dma = true;
    }

    hw->hspi.Instance               = cfg->instance;
    hw->hspi.Init.Mode              = SPI_MODE_MASTER;
    hw->hspi.Init.Direction         = SPI_DIRECTION_2LINES;
    hw->hspi.Init.DataSize          = SPI_DATASIZE_8BIT;
    hw->hspi.Init.CLKPolarity       = SPI_POLARITY_LOW;
    hw->hspi.Init.CLKPhase          = SPI_PHASE_1EDGE;
    hw->hspi.Init.NSS               = SPI_NSS_SOFT;
    hw->hspi.Init.BaudRatePrescaler = cfg->baudrate_prescaler;
    hw->hspi.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    hw->hspi.Init.TIMode            = SPI_TIMODE_DISABLE;
    hw->hspi.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    hw->hspi.Init.CRCPolynomial     = 10u;

    return HAL_SPI_Init(&hw->hspi) == HAL_OK;
}

vso_hal_spi_t vso_stm32_spi_as_hal(vso_stm32_spi_t *hw)
{
    vso_hal_spi_t h = { .ops = &kStm32SpiOps, .ctx = hw };
    return h;
}

void vso_stm32_spi_dma_tx_irq_handler(vso_stm32_spi_t *hw)
{
    if (hw != NULL && hw->has_dma)
    {
        HAL_DMA_IRQHandler(&hw->hdma_tx);
    }
}

void vso_stm32_spi_irq_handler(vso_stm32_spi_t *hw)
{
    if (hw != NULL && hw->hspi.Instance != NULL)
    {
        HAL_SPI_IRQHandler(&hw->hspi);
    }
}

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == NULL)
    {
        return;
    }
    vso_stm32_spi_t *hw = (vso_stm32_spi_t *)hspi;
    if (hw->tx_cplt_cb != NULL)
    {
        hw->tx_cplt_cb(hw->tx_cplt_ctx);
    }
}
