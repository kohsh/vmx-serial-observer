/**
 * @file os_freertos.h
 * @brief FreeRTOS adapter exposing the opaque `vso_hal_os_t` interface (zero FreeRTOS headers leaked).
 *
 * @defgroup vso_freertos_os FreeRTOS OS Abstraction Implementation
 * @ingroup vso_client_firmware
 * @brief Encapsulates all FreeRTOS headers, handle types, and syscalls behind @ref vso_hal_if
 *        with zero mutable global state.
 * @{
 */
#pragma once

#include <vso/hal/os.h>

/** @brief Returns a bound `vso_hal_os_t` interface backed by FreeRTOS. */
vso_hal_os_t vso_os_freertos_interface(void);

/**
 * @brief Application-provided fatal hook invoked on stack overflow or OS heap exhaustion.
 * @param reason Human-readable fatal description string.
 */
void vso_board_on_os_fatal(const char *reason);

/** @} */ /* end of vso_freertos_os */
