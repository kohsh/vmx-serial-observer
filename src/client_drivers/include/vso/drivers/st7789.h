/**
 * @file st7789.h
 * @brief Portable ST7789VW 320x240 SPI+DMA display driver with LVGL-ready flush
 *        API.
 *
 * Decoupled from MCU peripherals via @ref vso_client_hal and OS synchronization
 * via @ref vso_client_os. All hardware handles (SPI, CS, DC, RST) and the
 * optional DMA completion semaphore are injected into `vsoSt7789Dev_t` at
 * initialization time.
 *
 * @addtogroup vso_client_drivers
 * @{
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/client_hal/gpio.h>
#include <vso/client_hal/spi.h>
#include <vso/client_os/os.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ========================================================================== */
/* Defines                                                                    */
/* ========================================================================== */

/**
 * @brief Default ST7789VW MADCTL for horizontal 320x240 landscape
 *        (MY | MV, RGB).
 */
#define VSO_ST7789_MADCTL_LANDSCAPE (0xA0U)

/** @brief Default ST7789VW COLMOD for 16-bit RGB565 pixels. */
#define VSO_ST7789_COLMOD_RGB565 (0x55U)

/* ========================================================================== */
/* Types                                                                      */
/* ========================================================================== */

/** @brief Configuration passed to `vsoSt7789Init()`. */
typedef struct vsoSt7789Config
{
    /** @brief Hardware SPI + DMA config (used when `spi.pOps == NULL`). */
    const vsoHalSpiConfig_t *pSpiCfg;
    /** @brief Hardware CS GPIO config (used when `cs.pOps == NULL`). */
    const vsoHalGpioConfig_t *pCsCfg;
    /** @brief Hardware DC GPIO config (used when `dc.pOps == NULL`). */
    const vsoHalGpioConfig_t *pDcCfg;
    /** @brief Hardware RST GPIO config (used when `rst.pOps == NULL`). */
    const vsoHalGpioConfig_t *pRstCfg;
    /** @brief Optional pre-bound SPI interface (for host mocks). */
    vsoHalSpi_t spi;
    /** @brief Optional pre-bound CS GPIO interface (for host mocks). */
    vsoHalGpio_t cs;
    /** @brief Optional pre-bound DC GPIO interface (for host mocks). */
    vsoHalGpio_t dc;
    /** @brief Optional pre-bound RST GPIO interface (for host mocks). */
    vsoHalGpio_t rst;
    /** @brief OS delay and semaphore operations. */
    vsoOs_t os;
    /**
     * @brief Optional pre-created binary semaphore (NULL -> created via OS).
     */
    vsoOsSem_t *pDmaDoneSem;
    /** @brief MADCTL register value (0 -> VSO_ST7789_MADCTL_LANDSCAPE). */
    uint8_t madctl;
    /** @brief COLMOD register value (0 -> VSO_ST7789_COLMOD_RGB565). */
    uint8_t colmod;
} vsoSt7789Config_t;

/**
 * @brief Per-instance ST7789VW display device owning its SPI + GPIO HAL
 *        objects.
 */
typedef struct vsoSt7789Dev
{
    /** @brief Owned SPI + TX DMA HAL object. */
    vsoHalSpiObj_t spi;
    /** @brief Owned chip-select GPIO HAL object. */
    vsoHalGpioObj_t cs;
    /** @brief Owned data/command GPIO HAL object. */
    vsoHalGpioObj_t dc;
    /** @brief Owned reset GPIO HAL object. */
    vsoHalGpioObj_t rst;
    vsoOs_t         os;
    vsoOsSem_t     *pDmaDoneSem;
    uint8_t         madctl;
    uint8_t         colmod;
    volatile bool   bDmaBusy;
    bool            bInitialized;
} vsoSt7789Dev_t;

/* ========================================================================== */
/* Public Function Declarations                                               */
/* ========================================================================== */

/**
 * @brief Initializes an ST7789VW display instance and executes the panel
 *        startup sequence.
 * @param pDev Display device instance pointer.
 * @param pCfg Hardware/OS bindings and panel orientation/color-mode
 *             configuration.
 * @return true on success.
 */
bool vsoSt7789Init(vsoSt7789Dev_t *pDev, const vsoSt7789Config_t *pCfg);

/**
 * @brief Asynchronously flushes an RGB565 pixel rectangle over SPI DMA
 *        (LVGL-compatible boundary).
 *
 * Waits for any in-flight DMA strip transfer before starting the new rectangle,
 * then launches SPI DMA and returns immediately so the CPU can render the next
 * ping-pong strip.
 *
 * @note Byte-swaps @p pPixels in-place into big-endian SPI wire order.
 */
void vsoSt7789FlushRect(vsoSt7789Dev_t *pDev, uint16_t x0, uint16_t y0,
                        uint16_t x1, uint16_t y1, uint16_t *pPixels);

/**
 * @brief Blocks until any in-flight SPI DMA transfer has completed and CS is
 *        released.
 */
void vsoSt7789WaitIdle(vsoSt7789Dev_t *pDev);

/**
 * @brief Callback invoked from SPI DMA TX-complete ISR for the given display
 *        instance.
 */
void vsoSt7789OnTxCpltIsr(vsoSt7789Dev_t *pDev);

/** @brief Dispatches the owned SPI peripheral interrupt for @p pDev. */
void vsoSt7789SpiIrqHandler(vsoSt7789Dev_t *pDev);

/** @brief Dispatches the owned SPI TX DMA interrupt for @p pDev. */
void vsoSt7789DmaTxIrqHandler(vsoSt7789Dev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vso_client_drivers */
