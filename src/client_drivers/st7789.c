/**
 * @file st7789.c
 * @brief Portable ST7789VW SPI+DMA display driver implementation (zero global
 *        state).
 */

/* ==== Application Includes ================================================ */
#include <vso/drivers/st7789.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Defines ============================================================= */

#define ST7789_CMD_SWRESET (0x01U)
#define ST7789_CMD_SLPOUT  (0x11U)
#define ST7789_CMD_NORON   (0x13U)
#define ST7789_CMD_INVON   (0x21U)
#define ST7789_CMD_DISPON  (0x29U)
#define ST7789_CMD_CASET   (0x2AU)
#define ST7789_CMD_RASET   (0x2BU)
#define ST7789_CMD_RAMWR   (0x2CU)
#define ST7789_CMD_MADCTL  (0x36U)
#define ST7789_CMD_COLMOD  (0x3AU)

/* MADCTL bits: MY (0x80) row order, MX (0x40) column order, MV (0x20)
 * row/column exchange. RGB order (bit 3 clear) for every orientation. */
#define ST7789_MADCTL_PORTRAIT           (0x00U)
#define ST7789_MADCTL_LANDSCAPE          (0x60U) /* MX | MV */
#define ST7789_MADCTL_PORTRAIT_INVERTED  (0xC0U) /* MY | MX */
#define ST7789_MADCTL_LANDSCAPE_INVERTED (0xA0U) /* MY | MV */

#define ST7789_COLMOD_RGB565 (0x55U)

#define ST7789_TX_TIMEOUT_MS  (100U)
#define ST7789_DMA_TIMEOUT_MS (500U)

/* ==== Forward Declarations ================================================ */

static bool
s_orientationToMadctl(vsoDisplayOrientation_t orientation, uint8_t *pOut);
static bool
s_pixelFormatToColmod(vsoDisplayPixelFormat_t pixelFormat, uint8_t *pOut);
static inline uint32_t s_rev16Pair(uint32_t val);
static void            s_spiTxCpltCb(void *pCtx);
static inline void     s_csLow(const vsoSt7789Dev_t *pDev);
static inline void     s_csHigh(const vsoSt7789Dev_t *pDev);
static inline void     s_dcCmd(const vsoSt7789Dev_t *pDev);
static inline void     s_dcData(const vsoSt7789Dev_t *pDev);
static void            s_writeCmdOnly(const vsoSt7789Dev_t *pDev, uint8_t cmd);
static void            s_writeCmdData(
    const vsoSt7789Dev_t *pDev,
    uint8_t               cmd,
    const uint8_t        *pData,
    uint16_t              len
);
static void s_setAddressWindowCsHeld(
    const vsoSt7789Dev_t *pDev,
    uint16_t              x0,
    uint16_t              y0,
    uint16_t              x1,
    uint16_t              y1
);
static bool s_bindGpio(
    vsoHalGpioObj_t          *pDst,
    vsoHalGpio_t              iface,
    const vsoHalGpioConfig_t *pHwCfg
);

/* ==== Public Function Implementations ===================================== */

bool
vsoSt7789Init
(
    vsoSt7789Dev_t          *pDev,
    const vsoSt7789Config_t *pCfg
)
{
    uint8_t madctl = 0U;
    uint8_t colmod = 0U;
    if (pDev == NULL || pCfg == NULL ||
        !s_orientationToMadctl(pCfg->orientation, &madctl) ||
        !s_pixelFormatToColmod(pCfg->pixelFormat, &colmod))
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (!s_bindGpio(&pDev->cs, pCfg->cs, pCfg->pCsCfg) ||
        !s_bindGpio(&pDev->dc, pCfg->dc, pCfg->pDcCfg) ||
        !s_bindGpio(&pDev->rst, pCfg->rst, pCfg->pRstCfg))
    {
        return false;
    }

    if (pCfg->spi.pOps != NULL)
    {
        pDev->spi.iface = pCfg->spi;
    }
    else if (pCfg->pSpiCfg != NULL)
    {
        vsoHalSpiConfig_t spiHw = *pCfg->pSpiCfg;
        spiHw.txCpltCb          = s_spiTxCpltCb;
        spiHw.pTxCpltCtx        = pDev;
        if (!vsoHalSpiCreate(&pDev->spi, &spiHw))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    pDev->os          = pCfg->os;
    pDev->pDmaDoneSem = pCfg->pDmaDoneSem;
    if (pDev->pDmaDoneSem == NULL && pDev->os.pOps != NULL &&
        pDev->os.pOps->semCreateBinary != NULL)
    {
        pDev->pDmaDoneSem = vsoOsSemCreateBinary(&pDev->os);
        if (pDev->pDmaDoneSem == NULL)
        {
            return false;
        }
    }
    pDev->madctl   = madctl;
    pDev->colmod   = colmod;
    pDev->bDmaBusy = false;

    if (pDev->pDmaDoneSem != NULL)
    {
        vsoOsSemGive(&pDev->os, pDev->pDmaDoneSem);
    }

    s_csHigh(pDev);
    s_dcData(pDev);

    /* Hardware reset pulse. */
    vsoHalGpioWrite(&pDev->rst.iface, false);
    vsoOsDelayMs(&pDev->os, 20U);
    vsoHalGpioWrite(&pDev->rst.iface, true);
    vsoOsDelayMs(&pDev->os, 120U);

    /* ST7789VW initialization sequence. */
    s_writeCmdOnly(pDev, ST7789_CMD_SWRESET);
    vsoOsDelayMs(&pDev->os, 120U);

    s_writeCmdOnly(pDev, ST7789_CMD_SLPOUT);
    vsoOsDelayMs(&pDev->os, 120U);

    s_writeCmdData(pDev, ST7789_CMD_COLMOD, &pDev->colmod, 1U);
    s_writeCmdData(pDev, ST7789_CMD_MADCTL, &pDev->madctl, 1U);

    s_writeCmdOnly(pDev, ST7789_CMD_INVON);
    s_writeCmdOnly(pDev, ST7789_CMD_NORON);
    s_writeCmdOnly(pDev, ST7789_CMD_DISPON);
    vsoOsDelayMs(&pDev->os, 20U);

    pDev->bInitialized = true;
    return true;
}

void
vsoSt7789WaitIdle
(
    vsoSt7789Dev_t *pDev
)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    if (pDev->bDmaBusy && pDev->pDmaDoneSem != NULL &&
        vsoOsIsSchedulerRunning(&pDev->os))
    {
        (void)vsoOsSemTake(&pDev->os, pDev->pDmaDoneSem, ST7789_DMA_TIMEOUT_MS);
        pDev->bDmaBusy = false;
        vsoOsSemGive(&pDev->os, pDev->pDmaDoneSem);
    }
}

void
vsoSt7789FlushRect
(
    vsoSt7789Dev_t *pDev,
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    uint16_t       *pPixels
)
{
    if (pDev == NULL || !pDev->bInitialized || pPixels == NULL || x1 < x0 ||
        y1 < y0)
    {
        return;
    }

    uint32_t pixelCount = (uint32_t)(x1 - x0 + 1U) * (uint32_t)(y1 - y0 + 1U);
    uint32_t byteCount  = pixelCount * 2U;

    /* Wait for previous DMA strip to finish before mutating SPI bus state. */
    if (pDev->pDmaDoneSem != NULL && vsoOsIsSchedulerRunning(&pDev->os))
    {
        (void)vsoOsSemTake(&pDev->os, pDev->pDmaDoneSem, ST7789_DMA_TIMEOUT_MS);
    }

    /*
     * Byte-swap native RGB565 into big-endian SPI wire order
     * (2 pixels per iteration).
     */
    uint32_t *p32   = (uint32_t *)pPixels;
    uint32_t  pairs = pixelCount / 2U;
    for (uint32_t i = 0U; i < pairs; ++i)
    {
        p32[i] = s_rev16Pair(p32[i]);
    }
    if ((pixelCount & 1U) != 0U)
    {
        uint32_t last = pPixels[pixelCount - 1U];
        pPixels[pixelCount - 1U] =
            (uint16_t)((last >> 8U) | ((last & 0xFFU) << 8U));
    }

    s_setAddressWindowCsHeld(pDev, x0, y0, x1, y1);

    if (pDev->pDmaDoneSem != NULL && vsoOsIsSchedulerRunning(&pDev->os) &&
        byteCount <= 0xFFFFU)
    {
        pDev->bDmaBusy = true;
        if (!vsoHalSpiTransmitDma(
                &pDev->spi.iface, (const uint8_t *)pPixels, (uint16_t)byteCount
            ))
        {
            pDev->bDmaBusy = false;
            (void)vsoHalSpiTransmit(
                &pDev->spi.iface, (const uint8_t *)pPixels, (uint16_t)byteCount,
                ST7789_DMA_TIMEOUT_MS
            );
            s_csHigh(pDev);
            vsoOsSemGive(&pDev->os, pDev->pDmaDoneSem);
        }
    }
    else
    {
        (void)vsoHalSpiTransmit(
            &pDev->spi.iface, (const uint8_t *)pPixels, (uint16_t)byteCount,
            ST7789_DMA_TIMEOUT_MS
        );
        s_csHigh(pDev);
        if (pDev->pDmaDoneSem != NULL)
        {
            vsoOsSemGive(&pDev->os, pDev->pDmaDoneSem);
        }
    }
}

void
vsoSt7789OnTxCpltIsr
(
    vsoSt7789Dev_t *pDev
)
{
    if (pDev == NULL)
    {
        return;
    }

    s_csHigh(pDev);
    pDev->bDmaBusy = false;
    if (pDev->pDmaDoneSem != NULL)
    {
        vsoOsSemGiveFromIsr(&pDev->os, pDev->pDmaDoneSem);
    }
}

void
vsoSt7789SpiIrqHandler
(
    vsoSt7789Dev_t *pDev
)
{
    if (pDev != NULL)
    {
        vsoHalSpiIrqHandler(&pDev->spi);
    }
}

void
vsoSt7789DmaTxIrqHandler
(
    vsoSt7789Dev_t *pDev
)
{
    if (pDev != NULL)
    {
        vsoHalSpiDmaTxIrqHandler(&pDev->spi);
    }
}

/* ==== Static Function Implementations ===================================== */

static inline uint32_t
s_rev16Pair
(
    uint32_t val
)
{
    return ((val & 0x00FF00FFU) << 8U) | ((val & 0xFF00FF00U) >> 8U);
}

static void
s_spiTxCpltCb
(
    void *pCtx
)
{
    vsoSt7789OnTxCpltIsr((vsoSt7789Dev_t *)pCtx);
}

static inline void
s_csLow
(
    const vsoSt7789Dev_t *pDev
)
{
    vsoHalGpioWrite(&pDev->cs.iface, false);
}

static inline void
s_csHigh
(
    const vsoSt7789Dev_t *pDev
)
{
    vsoHalGpioWrite(&pDev->cs.iface, true);
}

static inline void
s_dcCmd
(
    const vsoSt7789Dev_t *pDev
)
{
    vsoHalGpioWrite(&pDev->dc.iface, false);
}

static inline void
s_dcData
(
    const vsoSt7789Dev_t *pDev
)
{
    vsoHalGpioWrite(&pDev->dc.iface, true);
}

static void
s_writeCmdOnly
(
    const vsoSt7789Dev_t *pDev,
    uint8_t               cmd
)
{
    s_csLow(pDev);
    s_dcCmd(pDev);
    (void)vsoHalSpiTransmit(&pDev->spi.iface, &cmd, 1U, ST7789_TX_TIMEOUT_MS);
    s_csHigh(pDev);
}

static void
s_writeCmdData
(
    const vsoSt7789Dev_t *pDev,
    uint8_t               cmd,
    const uint8_t        *pData,
    uint16_t              len
)
{
    s_csLow(pDev);
    s_dcCmd(pDev);
    (void)vsoHalSpiTransmit(&pDev->spi.iface, &cmd, 1U, ST7789_TX_TIMEOUT_MS);
    if (pData != NULL && len > 0U)
    {
        s_dcData(pDev);
        (void)vsoHalSpiTransmit(
            &pDev->spi.iface, pData, len, ST7789_TX_TIMEOUT_MS
        );
    }
    s_csHigh(pDev);
}

static void
s_setAddressWindowCsHeld
(
    const vsoSt7789Dev_t *pDev,
    uint16_t              x0,
    uint16_t              y0,
    uint16_t              x1,
    uint16_t              y1
)
{
    uint8_t caset[4] = {
        (uint8_t)(x0 >> 8U),
        (uint8_t)(x0 & 0xFFU),
        (uint8_t)(x1 >> 8U),
        (uint8_t)(x1 & 0xFFU),
    };
    uint8_t raset[4] = {
        (uint8_t)(y0 >> 8U),
        (uint8_t)(y0 & 0xFFU),
        (uint8_t)(y1 >> 8U),
        (uint8_t)(y1 & 0xFFU),
    };
    uint8_t cmd = 0U;

    s_csLow(pDev);

    cmd = ST7789_CMD_CASET;
    s_dcCmd(pDev);
    (void)vsoHalSpiTransmit(&pDev->spi.iface, &cmd, 1U, ST7789_TX_TIMEOUT_MS);
    s_dcData(pDev);
    (void)vsoHalSpiTransmit(&pDev->spi.iface, caset, 4U, ST7789_TX_TIMEOUT_MS);

    cmd = ST7789_CMD_RASET;
    s_dcCmd(pDev);
    (void)vsoHalSpiTransmit(&pDev->spi.iface, &cmd, 1U, ST7789_TX_TIMEOUT_MS);
    s_dcData(pDev);
    (void)vsoHalSpiTransmit(&pDev->spi.iface, raset, 4U, ST7789_TX_TIMEOUT_MS);

    cmd = ST7789_CMD_RAMWR;
    s_dcCmd(pDev);
    (void)vsoHalSpiTransmit(&pDev->spi.iface, &cmd, 1U, ST7789_TX_TIMEOUT_MS);

    s_dcData(pDev);
}

static bool
s_bindGpio
(
    vsoHalGpioObj_t          *pDst,
    vsoHalGpio_t              iface,
    const vsoHalGpioConfig_t *pHwCfg
)
{
    if (iface.pOps != NULL)
    {
        pDst->iface = iface;
        return true;
    }
    if (pHwCfg != NULL)
    {
        return vsoHalGpioCreate(pDst, pHwCfg);
    }
    return true; /* Optional control pin */
}

static bool
s_orientationToMadctl
(
    vsoDisplayOrientation_t orientation,
    uint8_t                *pOut
)
{
    switch (orientation)
    {
        case VSO_DISPLAY_ORIENTATION_PORTRAIT:
            *pOut = ST7789_MADCTL_PORTRAIT;
            return true;
        case VSO_DISPLAY_ORIENTATION_LANDSCAPE:
            *pOut = ST7789_MADCTL_LANDSCAPE;
            return true;
        case VSO_DISPLAY_ORIENTATION_PORTRAIT_INVERTED:
            *pOut = ST7789_MADCTL_PORTRAIT_INVERTED;
            return true;
        case VSO_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED:
            *pOut = ST7789_MADCTL_LANDSCAPE_INVERTED;
            return true;
        default: return false;
    }
}

static bool
s_pixelFormatToColmod
(
    vsoDisplayPixelFormat_t pixelFormat,
    uint8_t                *pOut
)
{
    switch (pixelFormat)
    {
        case VSO_DISPLAY_PIXEL_FORMAT_RGB565:
            *pOut = ST7789_COLMOD_RGB565;
            return true;
        default: return false;
    }
}
