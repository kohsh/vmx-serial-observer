/**
 * @file stm32_spi.c
 * @brief STM32F4 SPI master + TX DMA HAL implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/client_hal/spi.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Spi
{
    /** Must remain first member for container recovery in HAL callback. */
    SPI_HandleTypeDef       hspi;
    DMA_HandleTypeDef       hdmaTx;
    bool                    bHasDma;
    vmxDeckHalSpiTxCpltFn_t txCpltCb;
    void                   *pTxCpltCtx;
} stm32Spi_t;

_Static_assert(
    offsetof(stm32Spi_t, hspi) == 0U,
    "stm32Spi_t.hspi must be the first struct member"
);
_Static_assert(
    sizeof(stm32Spi_t) <= VMXDECK_HAL_SPI_STORAGE_SIZE,
    "VMXDECK_HAL_SPI_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Spi_t) <= 8U,
    "stm32Spi_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(vmxDeckHalSpiObj_t, storage) % 8U) == 0U,
    "vmxDeckHalSpiObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static SPI_TypeDef        *s_mapSpi(vmxDeckSpiId_t id);
static void                s_enableSpiClk(vmxDeckSpiId_t id);
static uint32_t            s_mapSpiPrescaler(vmxDeckSpiPrescaler_t prescaler);
static DMA_Stream_TypeDef *s_mapDmaStream(uint8_t controller, uint8_t stream);
static IRQn_Type           s_mapDmaIrqn(uint8_t controller, uint8_t stream);
static uint32_t            s_mapDmaChannel(uint8_t ch);
static void                s_enableDmaClk(uint8_t controller);
static bool                s_spiTransmit(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static bool s_spiTransmitDma(void *pCtx, const uint8_t *pData, uint16_t len);
static void s_spiTxCpltCb(SPI_HandleTypeDef *pHspi);

/* ==== Static Constants ==================================================== */

static const vmxDeckHalSpiOps_t stm32SpiOps = {
    .transmit    = s_spiTransmit,
    .transmitDma = s_spiTransmitDma,
};

/* ==== Public Function Implementations ===================================== */

bool
vmxDeckHalSpiCreate
(
    vmxDeckHalSpiObj_t          *pObj,
    const vmxDeckHalSpiConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    SPI_TypeDef *pSpiInst = s_mapSpi(pCfg->spi);
    if (pSpiInst == NULL)
    {
        return false;
    }

    stm32Spi_t *pHw = (stm32Spi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->txCpltCb   = pCfg->txCpltCb;
    pHw->pTxCpltCtx = pCfg->pTxCpltCtx;

    s_enableSpiClk(pCfg->spi);
    if (!vmxDeckHalGpioConfigureAf(&pCfg->pinSck) ||
        !vmxDeckHalGpioConfigureAf(&pCfg->pinMosi))
    {
        return false;
    }

    if (pCfg->dmaTx.bEnabled)
    {
        DMA_Stream_TypeDef *pStream =
            s_mapDmaStream(pCfg->dmaTx.controller, pCfg->dmaTx.stream);
        if (pStream == NULL)
        {
            return false;
        }
        s_enableDmaClk(pCfg->dmaTx.controller);

        pHw->hdmaTx.Instance       = pStream;
        pHw->hdmaTx.Init.Channel   = s_mapDmaChannel(pCfg->dmaTx.channel);
        pHw->hdmaTx.Init.Direction = DMA_MEMORY_TO_PERIPH;
        pHw->hdmaTx.Init.PeriphInc = DMA_PINC_DISABLE;
        pHw->hdmaTx.Init.MemInc    = DMA_MINC_ENABLE;
        pHw->hdmaTx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        pHw->hdmaTx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
        pHw->hdmaTx.Init.Mode                = DMA_NORMAL;
        pHw->hdmaTx.Init.Priority            = DMA_PRIORITY_MEDIUM;
        pHw->hdmaTx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;

        if (HAL_DMA_Init(&pHw->hdmaTx) != HAL_OK)
        {
            return false;
        }
        __HAL_LINKDMA(&pHw->hspi, hdmatx, pHw->hdmaTx);

        IRQn_Type dmaIrq =
            s_mapDmaIrqn(pCfg->dmaTx.controller, pCfg->dmaTx.stream);
        HAL_NVIC_SetPriority(dmaIrq, pCfg->dmaTx.irqPrio, 0U);
        HAL_NVIC_EnableIRQ(dmaIrq);
        pHw->bHasDma = true;
    }

    pHw->hspi.Instance               = pSpiInst;
    pHw->hspi.Init.Mode              = SPI_MODE_MASTER;
    pHw->hspi.Init.Direction         = SPI_DIRECTION_2LINES;
    pHw->hspi.Init.DataSize          = SPI_DATASIZE_8BIT;
    pHw->hspi.Init.CLKPolarity       = SPI_POLARITY_LOW;
    pHw->hspi.Init.CLKPhase          = SPI_PHASE_1EDGE;
    pHw->hspi.Init.NSS               = SPI_NSS_SOFT;
    pHw->hspi.Init.BaudRatePrescaler = s_mapSpiPrescaler(pCfg->prescaler);
    pHw->hspi.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    pHw->hspi.Init.TIMode            = SPI_TIMODE_DISABLE;
    pHw->hspi.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    pHw->hspi.Init.CRCPolynomial     = 10U;

    if (HAL_SPI_Init(&pHw->hspi) != HAL_OK)
    {
        return false;
    }

    if (HAL_SPI_RegisterCallback(
            &pHw->hspi, HAL_SPI_TX_COMPLETE_CB_ID, s_spiTxCpltCb
        ) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32SpiOps;
    pObj->iface.pCtx = pHw;
    return true;
}

void
vmxDeckHalSpiDmaTxIrqHandler
(
    vmxDeckHalSpiObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Spi_t *pHw = (stm32Spi_t *)pObj->iface.pCtx;
    if (pHw->bHasDma)
    {
        HAL_DMA_IRQHandler(&pHw->hdmaTx);
    }
}

void
vmxDeckHalSpiIrqHandler
(
    vmxDeckHalSpiObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Spi_t *pHw = (stm32Spi_t *)pObj->iface.pCtx;
    if (pHw->hspi.Instance != NULL)
    {
        HAL_SPI_IRQHandler(&pHw->hspi);
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_spiTxCpltCb
(
    SPI_HandleTypeDef *pHspi
)
{
    if (pHspi == NULL)
    {
        return;
    }
    stm32Spi_t *pHw = (stm32Spi_t *)pHspi;
    if (pHw->txCpltCb != NULL)
    {
        pHw->txCpltCb(pHw->pTxCpltCtx);
    }
}

static SPI_TypeDef *
s_mapSpi
(
    vmxDeckSpiId_t id
)
{
    switch (id)
    {
        case VMXDECK_SPI_1: return SPI1;
        case VMXDECK_SPI_2: return SPI2;
        case VMXDECK_SPI_3: return SPI3;
        default: return NULL;
    }
}

static void
s_enableSpiClk
(
    vmxDeckSpiId_t id
)
{
    switch (id)
    {
        case VMXDECK_SPI_1: __HAL_RCC_SPI1_CLK_ENABLE(); break;
        case VMXDECK_SPI_2: __HAL_RCC_SPI2_CLK_ENABLE(); break;
        case VMXDECK_SPI_3: __HAL_RCC_SPI3_CLK_ENABLE(); break;
        default: break;
    }
}

static uint32_t
s_mapSpiPrescaler
(
    vmxDeckSpiPrescaler_t prescaler
)
{
    switch (prescaler)
    {
        case VMXDECK_SPI_PRESCALER_2: return SPI_BAUDRATEPRESCALER_2;
        case VMXDECK_SPI_PRESCALER_4: return SPI_BAUDRATEPRESCALER_4;
        case VMXDECK_SPI_PRESCALER_8: return SPI_BAUDRATEPRESCALER_8;
        case VMXDECK_SPI_PRESCALER_16: return SPI_BAUDRATEPRESCALER_16;
        case VMXDECK_SPI_PRESCALER_32: return SPI_BAUDRATEPRESCALER_32;
        case VMXDECK_SPI_PRESCALER_64: return SPI_BAUDRATEPRESCALER_64;
        case VMXDECK_SPI_PRESCALER_128: return SPI_BAUDRATEPRESCALER_128;
        case VMXDECK_SPI_PRESCALER_256: return SPI_BAUDRATEPRESCALER_256;
        default: return SPI_BAUDRATEPRESCALER_8;
    }
}

static DMA_Stream_TypeDef *
s_mapDmaStream
(
    uint8_t controller,
    uint8_t stream
)
{
    static DMA_Stream_TypeDef *const pDma1Streams[8] = {
        DMA1_Stream0, DMA1_Stream1, DMA1_Stream2, DMA1_Stream3,
        DMA1_Stream4, DMA1_Stream5, DMA1_Stream6, DMA1_Stream7,
    };
    static DMA_Stream_TypeDef *const pDma2Streams[8] = {
        DMA2_Stream0, DMA2_Stream1, DMA2_Stream2, DMA2_Stream3,
        DMA2_Stream4, DMA2_Stream5, DMA2_Stream6, DMA2_Stream7,
    };
    if (stream >= 8U)
    {
        return NULL;
    }
    if (controller == 1U)
    {
        return pDma1Streams[stream];
    }
    if (controller == 2U)
    {
        return pDma2Streams[stream];
    }
    return NULL;
}

static IRQn_Type
s_mapDmaIrqn
(
    uint8_t controller,
    uint8_t stream
)
{
    static const IRQn_Type dma1Irq[8] = {
        DMA1_Stream0_IRQn, DMA1_Stream1_IRQn, DMA1_Stream2_IRQn,
        DMA1_Stream3_IRQn, DMA1_Stream4_IRQn, DMA1_Stream5_IRQn,
        DMA1_Stream6_IRQn, DMA1_Stream7_IRQn,
    };
    static const IRQn_Type dma2Irq[8] = {
        DMA2_Stream0_IRQn, DMA2_Stream1_IRQn, DMA2_Stream2_IRQn,
        DMA2_Stream3_IRQn, DMA2_Stream4_IRQn, DMA2_Stream5_IRQn,
        DMA2_Stream6_IRQn, DMA2_Stream7_IRQn,
    };
    if (stream >= 8U)
    {
        return DMA2_Stream0_IRQn;
    }
    return (controller == 1U) ? dma1Irq[stream] : dma2Irq[stream];
}

static uint32_t
s_mapDmaChannel
(
    uint8_t ch
)
{
    static const uint32_t channels[8] = {
        DMA_CHANNEL_0, DMA_CHANNEL_1, DMA_CHANNEL_2, DMA_CHANNEL_3,
        DMA_CHANNEL_4, DMA_CHANNEL_5, DMA_CHANNEL_6, DMA_CHANNEL_7,
    };
    return (ch < 8U) ? channels[ch] : DMA_CHANNEL_0;
}

static void
s_enableDmaClk
(
    uint8_t controller
)
{
    if (controller == 1U)
    {
        __HAL_RCC_DMA1_CLK_ENABLE();
    }
    else if (controller == 2U)
    {
        __HAL_RCC_DMA2_CLK_ENABLE();
    }
}

static bool
s_spiTransmit
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
)
{
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || pHw->hspi.Instance == NULL || pData == NULL || len == 0U)
    {
        return false;
    }
    return HAL_SPI_Transmit(
               &pHw->hspi, (uint8_t *)(uintptr_t)pData, len, timeoutMs
           ) == HAL_OK;
}

static bool
s_spiTransmitDma
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len
)
{
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || !pHw->bHasDma || pHw->hspi.Instance == NULL ||
        pData == NULL || len == 0U)
    {
        return false;
    }
    return HAL_SPI_Transmit_DMA(&pHw->hspi, (uint8_t *)(uintptr_t)pData, len) ==
           HAL_OK;
}
