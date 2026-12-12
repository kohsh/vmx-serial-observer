/**
 * @file st7789.h
 * @brief Portable ST7789VW 320x240 SPI+DMA display driver with LVGL-ready flush
 *        API.
 *
 * Decoupled from MCU peripherals via @ref vmxdeck_client_hal and OS synchronization
 * via @ref vmxdeck_client_os. All hardware handles (SPI, CS, DC, RST) and the
 * optional DMA completion semaphore are injected into `vmxDeckSt7789Dev_t` at
 * initialization time.
 *
 * @addtogroup vmxdeck_client_drivers
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <vmxdeck/client_hal/gpio.h>
#include <vmxdeck/client_hal/spi.h>
#include <vmxdeck/client_os/os.h>
#include <vmxdeck/drivers/display_types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Configuration passed to `vmxDeckSt7789Init()`. */
typedef struct vmxDeckSt7789Config
{
    /** @brief Hardware SPI + DMA config (used when `spi.pOps == NULL`). */
    const vmxDeckHalSpiConfig_t *pSpiCfg;
    /** @brief Hardware CS GPIO config (used when `cs.pOps == NULL`). */
    const vmxDeckHalGpioConfig_t *pCsCfg;
    /** @brief Hardware DC GPIO config (used when `dc.pOps == NULL`). */
    const vmxDeckHalGpioConfig_t *pDcCfg;
    /** @brief Hardware RST GPIO config (used when `rst.pOps == NULL`). */
    const vmxDeckHalGpioConfig_t *pRstCfg;
    /** @brief Optional pre-bound SPI interface (for host mocks). */
    vmxDeckHalSpi_t spi;
    /** @brief Optional pre-bound CS GPIO interface (for host mocks). */
    vmxDeckHalGpio_t cs;
    /** @brief Optional pre-bound DC GPIO interface (for host mocks). */
    vmxDeckHalGpio_t dc;
    /** @brief Optional pre-bound RST GPIO interface (for host mocks). */
    vmxDeckHalGpio_t rst;
    /** @brief OS delay and semaphore operations. */
    vmxDeckOs_t os;
    /**
     * @brief Optional pre-created binary semaphore (NULL -> created via OS).
     */
    vmxDeckOsSem_t *pDmaDoneSem;
    /** @brief Required panel orientation (no default; 0 is rejected). */
    vmxDeckDisplayOrientation_t orientation;
    /** @brief Required pixel format (no default; 0 is rejected). */
    vmxDeckDisplayPixelFormat_t pixelFormat;
} vmxDeckSt7789Config_t;

/**
 * @brief Per-instance ST7789VW display device owning its SPI + GPIO HAL
 *        objects.
 */
typedef struct vmxDeckSt7789Dev
{
    /** @brief Owned SPI + TX DMA HAL object. */
    vmxDeckHalSpiObj_t spi;
    /** @brief Owned chip-select GPIO HAL object. */
    vmxDeckHalGpioObj_t cs;
    /** @brief Owned data/command GPIO HAL object. */
    vmxDeckHalGpioObj_t dc;
    /** @brief Owned reset GPIO HAL object. */
    vmxDeckHalGpioObj_t rst;
    vmxDeckOs_t         os;
    vmxDeckOsSem_t     *pDmaDoneSem;
    /** @brief MADCTL byte derived from the configured orientation. */
    uint8_t madctl;
    /** @brief COLMOD byte derived from the configured pixel format. */
    uint8_t       colmod;
    volatile bool bDmaBusy;
    bool          bInitialized;
} vmxDeckSt7789Dev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes an ST7789VW display instance and executes the panel
 *        startup sequence.
 * @param pDev Display device instance pointer.
 * @param pCfg Hardware/OS bindings and panel orientation/pixel-format
 *             configuration.
 * @return true on success; false if @p pCfg is NULL, a binding fails, or
 *         `orientation` / `pixelFormat` is not a supported enum value.
 */
bool
vmxDeckSt7789Init(vmxDeckSt7789Dev_t *pDev, const vmxDeckSt7789Config_t *pCfg);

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
void vmxDeckSt7789FlushRect(
    vmxDeckSt7789Dev_t *pDev,
    uint16_t            x0,
    uint16_t            y0,
    uint16_t            x1,
    uint16_t            y1,
    uint16_t           *pPixels
);

/**
 * @brief Blocks until any in-flight SPI DMA transfer has completed and CS is
 *        released.
 */
void vmxDeckSt7789WaitIdle(vmxDeckSt7789Dev_t *pDev);

/**
 * @brief Callback invoked from SPI DMA TX-complete ISR for the given display
 *        instance.
 */
void vmxDeckSt7789OnTxCpltIsr(vmxDeckSt7789Dev_t *pDev);

/** @brief Dispatches the owned SPI peripheral interrupt for @p pDev. */
void vmxDeckSt7789SpiIrqHandler(vmxDeckSt7789Dev_t *pDev);

/** @brief Dispatches the owned SPI TX DMA interrupt for @p pDev. */
void vmxDeckSt7789DmaTxIrqHandler(vmxDeckSt7789Dev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of vmxdeck_client_drivers */
