/**
 * @file task_protocol.h
 * @ingroup vso_client_firmware
 * @brief OS `ProtocolTask` entry point (receives `vsoSystem_t *` via `pArg`).
 */
#pragma once

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Drives host serial transport (USB-C CDC on silicon; USART1 in Renode),
 *        advances `vsoClientProto_t`, reacts to USB DTR/disconnect events, and
 *        updates status LED.
 * @param pArg Pointer to the root `vsoSystem_t` object tree.
 */
void vsoTaskProtocol(void *pArg);
