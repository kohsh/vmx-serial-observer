/**
 * @file hal_spi.c
 * @brief STM32F4 SPI master + TX DMA HAL implementation (opaque handle, zero globals).
 */
#include "hal_spi.h"
#include "internal/stm32_map.h"

#include <stddef.h>
#include <string.h>

struct vso_hal_spi_handle
{
    SPI_HandleTypeDef      hspi; /**< Must remain first member for container recovery in HAL callback. */
    DMA_HandleTypeDef      hdma_tx;
    bool                   has_dma;
    vso_hal_spi_tx_cplt_fn tx_cplt_cb;
    void                  *tx_cplt_ctx;
};

_Static_assert(offsetof(struct vso_hal_spi_handle, hspi) == 0u,
               "vso_hal_spi_handle.hspi must be the first struct member");
_Static_assert(sizeof(struct vso_hal_spi_handle) <= sizeof(vso_hal_spi_storage_t),
               "VSO_HAL_SPI_STORAGE_SIZE is too small");
_Static_assert(_Alignof(struct vso_hal_spi_handle) <= _Alignof(vso_hal_spi_storage_t),
               "vso_hal_spi_storage_t alignment is insufficient");

static bool stm32_spi_transmit(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms)
{
    struct vso_hal_spi_handle *hw = (struct vso_hal_spi_handle *)ctx;
    if (hw == NULL || hw->hspi.Instance == NULL || data == NULL || len == 0u)
    {
        return false;
    }
    return HAL_SPI_Transmit(&hw->hspi, (uint8_t *)(uintptr_t)data, len, timeout_ms) == HAL_OK;
}

static bool stm32_spi_transmit_dma(void *ctx, const uint8_t *data, uint16_t len)
{
    struct vso_hal_spi_handle *hw = (struct vso_hal_spi_handle *)ctx;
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

vso_hal_spi_handle_t *vso_hal_spi_init(
    vso_hal_spi_storage_t      *storage,
    const vso_hal_spi_config_t *cfg)
{
    if (storage == NULL || cfg == NULL)
    {
        return NULL;
    }

    SPI_TypeDef *spi_inst = vso_map_spi(cfg->spi);
    if (spi_inst == NULL)
    {
        return NULL;
    }

    struct vso_hal_spi_handle *hw = (struct vso_hal_spi_handle *)(void *)storage;
    memset(hw, 0, sizeof(*hw));
    hw->tx_cplt_cb  = cfg->tx_cplt_cb;
    hw->tx_cplt_ctx = cfg->tx_cplt_ctx;

    vso_enable_spi_clk(cfg->spi);
    vso_init_af_pin(&cfg->pin_sck);
    vso_init_af_pin(&cfg->pin_mosi);

    if (cfg->dma_tx.enabled)
    {
        DMA_Stream_TypeDef *stream = vso_map_dma_stream(cfg->dma_tx.controller, cfg->dma_tx.stream);
        if (stream == NULL)
        {
            return NULL;
        }
        vso_enable_dma_clk(cfg->dma_tx.controller);

        hw->hdma_tx.Instance                 = stream;
        hw->hdma_tx.Init.Channel             = vso_map_dma_channel(cfg->dma_tx.channel);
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
            return NULL;
        }
        __HAL_LINKDMA(&hw->hspi, hdmatx, hw->hdma_tx);

        IRQn_Type dma_irq = vso_map_dma_irqn(cfg->dma_tx.controller, cfg->dma_tx.stream);
        HAL_NVIC_SetPriority(dma_irq, cfg->dma_tx.irq_prio, 0u);
        HAL_NVIC_EnableIRQ(dma_irq);
        hw->has_dma = true;
    }

    hw->hspi.Instance               = spi_inst;
    hw->hspi.Init.Mode              = SPI_MODE_MASTER;
    hw->hspi.Init.Direction         = SPI_DIRECTION_2LINES;
    hw->hspi.Init.DataSize          = SPI_DATASIZE_8BIT;
    hw->hspi.Init.CLKPolarity       = SPI_POLARITY_LOW;
    hw->hspi.Init.CLKPhase          = SPI_PHASE_1EDGE;
    hw->hspi.Init.NSS               = SPI_NSS_SOFT;
    hw->hspi.Init.BaudRatePrescaler = vso_map_spi_prescaler(cfg->prescaler);
    hw->hspi.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    hw->hspi.Init.TIMode            = SPI_TIMODE_DISABLE;
    hw->hspi.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    hw->hspi.Init.CRCPolynomial     = 10u;

    if (HAL_SPI_Init(&hw->hspi) != HAL_OK)
    {
        return NULL;
    }

    return hw;
}

vso_hal_spi_t vso_hal_spi_as_interface(vso_hal_spi_handle_t *handle)
{
    vso_hal_spi_t h = { .ops = &kStm32SpiOps, .ctx = handle };
    return h;
}

void vso_hal_spi_dma_tx_irq_handler(vso_hal_spi_handle_t *handle)
{
    if (handle != NULL && handle->has_dma)
    {
        HAL_DMA_IRQHandler(&handle->hdma_tx);
    }
}

void vso_hal_spi_irq_handler(vso_hal_spi_handle_t *handle)
{
    if (handle != NULL && handle->hspi.Instance != NULL)
    {
        HAL_SPI_IRQHandler(&handle->hspi);
    }
}

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == NULL)
    {
        return;
    }
    struct vso_hal_spi_handle *hw = (struct vso_hal_spi_handle *)hspi;
    if (hw->tx_cplt_cb != NULL)
    {
        hw->tx_cplt_cb(hw->tx_cplt_ctx);
    }
}
