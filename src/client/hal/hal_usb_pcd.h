/**
 * @file hal_usb_pcd.h
 * @brief STM32F4 USB OTG FS PCD HAL adapter implementing `vso_hal_usb_pcd_t` (zero globals).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include "hal_rcc_util.h"

#include <vso/hal/usb_pcd.h>

#include <stm32f4xx_hal.h>

#include <stdbool.h>
#include <stdint.h>

/** @brief Event callback table dispatched from USB OTG FS ISR context. */
typedef struct vso_stm32_usb_pcd_callbacks
{
    void (*on_reset)(void *ctx);
    void (*on_disconnect)(void *ctx);
    void (*on_suspend)(void *ctx);
    void (*on_setup)(void *ctx, const uint8_t setup[8]);
    void (*on_data_in)(void *ctx, uint8_t epnum);
    void (*on_data_out)(void *ctx, uint8_t epnum);
} vso_stm32_usb_pcd_callbacks_t;

/** @brief Configuration for an STM32 USB OTG FS device controller instance. */
typedef struct vso_stm32_usb_pcd_config
{
    USB_OTG_GlobalTypeDef              *instance;   /**< USB OTG core base (e.g. USB_OTG_FS). */
    vso_stm32_af_pin_t                  pin_dm;     /**< D- AF pin descriptor (e.g. PA11). */
    vso_stm32_af_pin_t                  pin_dp;     /**< D+ AF pin descriptor (e.g. PA12). */
    IRQn_Type                           irqn;       /**< NVIC IRQ number (e.g. OTG_FS_IRQn). */
    uint32_t                            irq_prio;   /**< NVIC preemption priority. */
    const vso_stm32_usb_pcd_callbacks_t *callbacks; /**< Driver ISR callbacks. */
    void                               *cb_ctx;     /**< Context pointer passed to callbacks. */
} vso_stm32_usb_pcd_config_t;

/** @brief Concrete STM32 USB PCD instance (lives inside the global object tree). */
typedef struct vso_stm32_usb_pcd
{
    PCD_HandleTypeDef                   hpcd;
    vso_stm32_usb_pcd_config_t          cfg;
    bool                                started;
} vso_stm32_usb_pcd_t;

/** @brief Binds configuration and callbacks into @p hw (hardware starts when `start()` is invoked). */
bool vso_stm32_usb_pcd_init(vso_stm32_usb_pcd_t *hw, const vso_stm32_usb_pcd_config_t *cfg);

/** @brief Returns a portable `vso_hal_usb_pcd_t` interface bound to @p hw. */
vso_hal_usb_pcd_t vso_stm32_usb_pcd_as_hal(vso_stm32_usb_pcd_t *hw);

/** @brief Dispatches the OTG_FS interrupt for @p hw. */
void vso_stm32_usb_pcd_irq_handler(vso_stm32_usb_pcd_t *hw);

/** @} */ /* end of vso_stm32_hal */
