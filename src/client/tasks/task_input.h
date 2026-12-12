/**
 * @file task_input.h
 * @ingroup vmxdeck_client_firmware
 * @brief OS `InputTask` entry point (receives `vmxDeckSystem_t *` via `pArg`).
 */
#pragma once

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Polls both rotary encoder devices at 100 Hz and queues semantic input
 *        events.
 * @param pArg Pointer to the root `vmxDeckSystem_t` object tree.
 */
void vmxDeckTaskInput(void *pArg);
