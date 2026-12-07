/**
 * @file task_input.h
 * @ingroup vso_client_firmware
 * @brief OS `InputTask` entry point (receives `vsoSystem_t *` via `pArg`).
 */
#pragma once

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Polls both rotary encoder devices at 100 Hz and queues semantic input
 *        events.
 * @param pArg Pointer to the root `vsoSystem_t` object tree.
 */
void vsoTaskInput(void *pArg);
