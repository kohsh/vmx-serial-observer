/**
 * @file hal_freertos_os.h
 * @brief FreeRTOS implementation of `vso_hal_os_t` (stateless, zero globals).
 *
 * @addtogroup vso_stm32_hal
 * @{
 */
#pragma once

#include <vso/hal/os.h>

/** @brief Returns a bound `vso_hal_os_t` backed by FreeRTOS + STM32 HAL_Delay. */
vso_hal_os_t vso_stm32_freertos_os(void);

/** @} */ /* end of vso_stm32_hal */
