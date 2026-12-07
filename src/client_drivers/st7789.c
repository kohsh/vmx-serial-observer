/**
 * @file st7789.c
 * @brief Portable ST7789VW SPI+DMA display driver implementation (zero global state).
 */
#include <vso/drivers/st7789.h>

#include <string.h>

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

#define ST7789_TX_TIMEOUT_MS   (100u)
#define ST7789_DMA_TIMEOUT_MS  (500u)

/* ==== Internal Helpers =================================================== */

static inline uint32_t rev16_pair(uint32_t v)
{
    return ((v & 0x00FF00FFu) << 8) | ((v & 0xFF00FF00u) >> 8);
}

static void spi_tx_cplt_cb(void *ctx)
{
    vso_st7789_on_tx_cplt_isr((vso_st7789_dev_t *)ctx);
}

static inline void cs_low(const vso_st7789_dev_t *dev)
{
    vso_hal_gpio_write(&dev->cs.iface, false);
}

static inline void cs_high(const vso_st7789_dev_t *dev)
{
    vso_hal_gpio_write(&dev->cs.iface, true);
}

static inline void dc_cmd(const vso_st7789_dev_t *dev)
{
    vso_hal_gpio_write(&dev->dc.iface, false);
}

static inline void dc_data(const vso_st7789_dev_t *dev)
{
    vso_hal_gpio_write(&dev->dc.iface, true);
}

static void write_cmd_only(const vso_st7789_dev_t *dev, uint8_t cmd)
{
    cs_low(dev);
    dc_cmd(dev);
    (void)vso_hal_spi_transmit(&dev->spi.iface, &cmd, 1u, ST7789_TX_TIMEOUT_MS);
    cs_high(dev);
}

static void write_cmd_data(const vso_st7789_dev_t *dev, uint8_t cmd, const uint8_t *data, uint16_t len)
{
    cs_low(dev);
    dc_cmd(dev);
    (void)vso_hal_spi_transmit(&dev->spi.iface, &cmd, 1u, ST7789_TX_TIMEOUT_MS);
    if (data != NULL && len > 0u)
    {
        dc_data(dev);
        (void)vso_hal_spi_transmit(&dev->spi.iface, data, len, ST7789_TX_TIMEOUT_MS);
    }
    cs_high(dev);
}

static void set_address_window_cs_held(
    const vso_st7789_dev_t *dev,
    uint16_t                x0,
    uint16_t                y0,
    uint16_t                x1,
    uint16_t                y1)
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

    cs_low(dev);

    cmd = ST7789_CMD_CASET;
    dc_cmd(dev);
    (void)vso_hal_spi_transmit(&dev->spi.iface, &cmd, 1u, ST7789_TX_TIMEOUT_MS);
    dc_data(dev);
    (void)vso_hal_spi_transmit(&dev->spi.iface, caset, 4u, ST7789_TX_TIMEOUT_MS);

    cmd = ST7789_CMD_RASET;
    dc_cmd(dev);
    (void)vso_hal_spi_transmit(&dev->spi.iface, &cmd, 1u, ST7789_TX_TIMEOUT_MS);
    dc_data(dev);
    (void)vso_hal_spi_transmit(&dev->spi.iface, raset, 4u, ST7789_TX_TIMEOUT_MS);

    cmd = ST7789_CMD_RAMWR;
    dc_cmd(dev);
    (void)vso_hal_spi_transmit(&dev->spi.iface, &cmd, 1u, ST7789_TX_TIMEOUT_MS);

    dc_data(dev);
}

static bool bind_gpio(vso_hal_gpio_obj_t *dst, vso_hal_gpio_t iface, const vso_hal_gpio_config_t *hw_cfg)
{
    if (iface.ops != NULL)
    {
        dst->iface = iface;
        return true;
    }
    if (hw_cfg != NULL)
    {
        return vso_hal_gpio_create(dst, hw_cfg);
    }
    return true; /* Optional control pin */
}

/* ==== Public Functions =================================================== */

bool vso_st7789_init(vso_st7789_dev_t *dev, const vso_st7789_config_t *cfg)
{
    if (dev == NULL || cfg == NULL)
    {
        return false;
    }

    memset(dev, 0, sizeof(*dev));

    if (!bind_gpio(&dev->cs, cfg->cs, cfg->cs_cfg) ||
        !bind_gpio(&dev->dc, cfg->dc, cfg->dc_cfg) ||
        !bind_gpio(&dev->rst, cfg->rst, cfg->rst_cfg))
    {
        return false;
    }

    if (cfg->spi.ops != NULL)
    {
        dev->spi.iface = cfg->spi;
    }
    else if (cfg->spi_cfg != NULL)
    {
        vso_hal_spi_config_t spi_hw = *cfg->spi_cfg;
        spi_hw.tx_cplt_cb           = spi_tx_cplt_cb;
        spi_hw.tx_cplt_ctx          = dev;
        if (!vso_hal_spi_create(&dev->spi, &spi_hw))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    dev->os           = cfg->os;
    dev->dma_done_sem = cfg->dma_done_sem;
    if (dev->dma_done_sem == NULL &&
        dev->os.ops != NULL &&
        dev->os.ops->sem_create_binary != NULL)
    {
        dev->dma_done_sem = vso_os_sem_create_binary(&dev->os);
        if (dev->dma_done_sem == NULL)
        {
            return false;
        }
    }
    dev->madctl   = (cfg->madctl != 0u) ? cfg->madctl : VSO_ST7789_MADCTL_LANDSCAPE;
    dev->colmod   = (cfg->colmod != 0u) ? cfg->colmod : VSO_ST7789_COLMOD_RGB565;
    dev->dma_busy = false;

    if (dev->dma_done_sem != NULL)
    {
        vso_os_sem_give(&dev->os, dev->dma_done_sem);
    }

    cs_high(dev);
    dc_data(dev);

    /* Hardware reset pulse. */
    vso_hal_gpio_write(&dev->rst.iface, false);
    vso_os_delay_ms(&dev->os, 20u);
    vso_hal_gpio_write(&dev->rst.iface, true);
    vso_os_delay_ms(&dev->os, 120u);

    /* ST7789VW initialization sequence. */
    write_cmd_only(dev, ST7789_CMD_SWRESET);
    vso_os_delay_ms(&dev->os, 120u);

    write_cmd_only(dev, ST7789_CMD_SLPOUT);
    vso_os_delay_ms(&dev->os, 120u);

    write_cmd_data(dev, ST7789_CMD_COLMOD, &dev->colmod, 1u);
    write_cmd_data(dev, ST7789_CMD_MADCTL, &dev->madctl, 1u);

    write_cmd_only(dev, ST7789_CMD_INVON);
    write_cmd_only(dev, ST7789_CMD_NORON);
    write_cmd_only(dev, ST7789_CMD_DISPON);
    vso_os_delay_ms(&dev->os, 20u);

    dev->initialized = true;
    return true;
}

void vso_st7789_wait_idle(vso_st7789_dev_t *dev)
{
    if (dev == NULL || !dev->initialized)
    {
        return;
    }

    if (dev->dma_busy && dev->dma_done_sem != NULL && vso_os_is_scheduler_running(&dev->os))
    {
        (void)vso_os_sem_take(&dev->os, dev->dma_done_sem, ST7789_DMA_TIMEOUT_MS);
        dev->dma_busy = false;
        vso_os_sem_give(&dev->os, dev->dma_done_sem);
    }
}

void vso_st7789_flush_rect(
    vso_st7789_dev_t *dev,
    uint16_t          x0,
    uint16_t          y0,
    uint16_t          x1,
    uint16_t          y1,
    uint16_t         *pixels)
{
    if (dev == NULL || !dev->initialized || pixels == NULL || x1 < x0 || y1 < y0)
    {
        return;
    }

    uint32_t pixel_count = (uint32_t)(x1 - x0 + 1u) * (uint32_t)(y1 - y0 + 1u);
    uint32_t byte_count  = pixel_count * 2u;

    /* Wait for previous DMA strip to finish before mutating SPI bus state. */
    if (dev->dma_done_sem != NULL && vso_os_is_scheduler_running(&dev->os))
    {
        (void)vso_os_sem_take(&dev->os, dev->dma_done_sem, ST7789_DMA_TIMEOUT_MS);
    }

    /* Byte-swap native RGB565 into big-endian SPI wire order (2 pixels per iteration). */
    uint32_t *p32   = (uint32_t *)pixels;
    uint32_t  pairs = pixel_count / 2u;
    for (uint32_t i = 0u; i < pairs; ++i)
    {
        p32[i] = rev16_pair(p32[i]);
    }
    if ((pixel_count & 1u) != 0u)
    {
        uint16_t last = pixels[pixel_count - 1u];
        pixels[pixel_count - 1u] = (uint16_t)((last >> 8) | (last << 8));
    }

    set_address_window_cs_held(dev, x0, y0, x1, y1);

    if (dev->dma_done_sem != NULL &&
        vso_os_is_scheduler_running(&dev->os) &&
        byte_count <= 0xFFFFu)
    {
        dev->dma_busy = true;
        if (!vso_hal_spi_transmit_dma(&dev->spi.iface, (const uint8_t *)pixels, (uint16_t)byte_count))
        {
            dev->dma_busy = false;
            (void)vso_hal_spi_transmit(&dev->spi.iface, (const uint8_t *)pixels, (uint16_t)byte_count, ST7789_DMA_TIMEOUT_MS);
            cs_high(dev);
            vso_os_sem_give(&dev->os, dev->dma_done_sem);
        }
    }
    else
    {
        (void)vso_hal_spi_transmit(&dev->spi.iface, (const uint8_t *)pixels, (uint16_t)byte_count, ST7789_DMA_TIMEOUT_MS);
        cs_high(dev);
        if (dev->dma_done_sem != NULL)
        {
            vso_os_sem_give(&dev->os, dev->dma_done_sem);
        }
    }
}

void vso_st7789_on_tx_cplt_isr(vso_st7789_dev_t *dev)
{
    if (dev == NULL)
    {
        return;
    }

    cs_high(dev);
    dev->dma_busy = false;
    if (dev->dma_done_sem != NULL)
    {
        vso_os_sem_give_from_isr(&dev->os, dev->dma_done_sem);
    }
}

void vso_st7789_spi_irq_handler(vso_st7789_dev_t *dev)
{
    if (dev != NULL)
    {
        vso_hal_spi_irq_handler(&dev->spi);
    }
}

void vso_st7789_dma_tx_irq_handler(vso_st7789_dev_t *dev)
{
    if (dev != NULL)
    {
        vso_hal_spi_dma_tx_irq_handler(&dev->spi);
    }
}
