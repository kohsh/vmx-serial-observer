/**
 * @file hal_spi.h
 * @brief STM32F4 SPI master + TX DMA HAL adapter implementing `vso_hal_spi_t` (zero globals).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_rcc_util.h"

#include <vso/hal/spi.h>

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Callback invoked in ISR context when an SPI DMA TX transfer completes. */
typedef void (*vso_stm32_spi_tx_cplt_fn)(void *ctx);

/** @brief Configuration for an STM32 SPI master + TX DMA stream instance. */
typedef struct vso_stm32_spi_config
{
    SPI_TypeDef             *instance;            /**< SPI peripheral base (e.g. SPI1). */
    uint32_t                 baudrate_prescaler;  /**< e.g. SPI_BAUDRATEPRESCALER_4. */
    vso_stm32_af_pin_t       pin_sck;             /**< SCK AF pin descriptor. */
    vso_stm32_af_pin_t       pin_mosi;            /**< MOSI AF pin descriptor. */
    DMA_Stream_TypeDef      *dma_tx_stream;       /**< TX DMA stream (e.g. DMA2_Stream3), or NULL. */
    uint32_t                 dma_tx_channel;      /**< TX DMA channel (e.g. DMA_CHANNEL_3). */
    IRQn_Type                dma_tx_irqn;         /**< TX DMA NVIC IRQ number. */
    uint32_t                 dma_tx_irq_prio;     /**< TX DMA NVIC preemption priority. */
    vso_stm32_spi_tx_cplt_fn tx_cplt_cb;          /**< Optional ISR callback on DMA TX completion. */
    void                    *tx_cplt_ctx;         /**< Context pointer passed to @p tx_cplt_cb. */
} vso_stm32_spi_config_t;

/** @brief Concrete STM32 SPI + TX DMA instance (lives inside the global object tree). */
typedef struct vso_stm32_spi
{
    SPI_HandleTypeDef        hspi; /**< Must remain first member for container recovery in HAL callback. */
    DMA_HandleTypeDef        hdma_tx;
    bool                     has_dma;
    vso_stm32_spi_tx_cplt_fn tx_cplt_cb;
    void                    *tx_cplt_ctx;
} vso_stm32_spi_t;

/** @brief Enables clocks, configures AF pins + DMA + NVIC, and initializes SPI @p hw. */
bool vso_stm32_spi_init(vso_stm32_spi_t *hw, const vso_stm32_spi_config_t *cfg);

/** @brief Returns a portable `vso_hal_spi_t` interface bound to @p hw. */
vso_hal_spi_t vso_stm32_spi_as_hal(vso_stm32_spi_t *hw);

/** @brief Dispatches the TX DMA stream interrupt for @p hw. */
void vso_stm32_spi_dma_tx_irq_handler(vso_stm32_spi_t *hw);

/** @brief Dispatches the SPI peripheral interrupt for @p hw. */
void vso_stm32_spi_irq_handler(vso_stm32_spi_t *hw);

/** @} */ /* end of vso_stm32_hal */
