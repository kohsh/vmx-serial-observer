/**
 * @file stm32_spi.c
 * @brief STM32F4 SPI master + TX DMA HAL implementation (opaque handle, zero globals).
 */
#include <vso/hal/spi.h>
#include "stm32_map.h"

#include <stddef.h>
#include <string.h>

typedef struct stm32_spi
{
    SPI_HandleTypeDef      hspi; /**< Must remain first member for container recovery in HAL callback. */
    DMA_HandleTypeDef      hdma_tx;
    bool                   has_dma;
    vso_hal_spi_tx_cplt_fn tx_cplt_cb;
    void                  *tx_cplt_ctx;
} stm32_spi_t;

_Static_assert(offsetof(stm32_spi_t, hspi) == 0u,
               "stm32_spi_t.hspi must be the first struct member");
_Static_assert(sizeof(stm32_spi_t) <= VSO_HAL_SPI_STORAGE_SIZE,
               "VSO_HAL_SPI_STORAGE_SIZE is too small");
_Static_assert(_Alignof(stm32_spi_t) <= 8u,
               "stm32_spi_t alignment exceeds storage alignment");
_Static_assert((offsetof(vso_hal_spi_obj_t, storage) % 8u) == 0u,
               "vso_hal_spi_obj_t.storage must be 8-byte aligned");

static bool stm32_spi_transmit(void *ctx, const uint8_t *data, uint16_t len, uint32_t timeout_ms)
{
    stm32_spi_t *hw = (stm32_spi_t *)ctx;
    if (hw == NULL || hw->hspi.Instance == NULL || data == NULL || len == 0u)
    {
        return false;
    }
    return HAL_SPI_Transmit(&hw->hspi, (uint8_t *)(uintptr_t)data, len, timeout_ms) == HAL_OK;
}

static bool stm32_spi_transmit_dma(void *ctx, const uint8_t *data, uint16_t len)
{
    stm32_spi_t *hw = (stm32_spi_t *)ctx;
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

bool vso_hal_spi_create(
    vso_hal_spi_obj_t          *obj,
    const vso_hal_spi_config_t *cfg)
{
    if (obj == NULL || cfg == NULL)
    {
        return false;
    }

    SPI_TypeDef *spi_inst = vso_map_spi(cfg->spi);
    if (spi_inst == NULL)
    {
        return false;
    }

    stm32_spi_t *hw = (stm32_spi_t *)(void *)obj->storage;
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
            return false;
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
            return false;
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
        return false;
    }

    obj->iface.ops = &kStm32SpiOps;
    obj->iface.ctx = hw;
    return true;
}

void vso_hal_spi_dma_tx_irq_handler(vso_hal_spi_obj_t *obj)
{
    if (obj == NULL || obj->iface.ctx == NULL)
    {
        return;
    }
    stm32_spi_t *hw = (stm32_spi_t *)obj->iface.ctx;
    if (hw->has_dma)
    {
        HAL_DMA_IRQHandler(&hw->hdma_tx);
    }
}

void vso_hal_spi_irq_handler(vso_hal_spi_obj_t *obj)
{
    if (obj == NULL || obj->iface.ctx == NULL)
    {
        return;
    }
    stm32_spi_t *hw = (stm32_spi_t *)obj->iface.ctx;
    if (hw->hspi.Instance != NULL)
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
    stm32_spi_t *hw = (stm32_spi_t *)hspi;
    if (hw->tx_cplt_cb != NULL)
    {
        hw->tx_cplt_cb(hw->tx_cplt_ctx);
    }
}
