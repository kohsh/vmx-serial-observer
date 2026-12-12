/**
 * @file task_protocol.h
 * @ingroup vmxdeck_client_firmware
 * @brief OS `ProtocolTask` entry point (receives `vmxDeckSystem_t *` via `pArg`).
 */
#pragma once

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Drives host serial transport (USB-C CDC on silicon; USART1 in Renode),
 *        advances `vmxDeckClientProto_t`, reacts to USB DTR/disconnect events, and
 *        updates status LED.
 * @param pArg Pointer to the root `vmxDeckSystem_t` object tree.
 */
void vmxDeckTaskProtocol(void *pArg);
