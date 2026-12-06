/**
 * @file task_protocol.h
 * @ingroup vso_client_firmware
 * @brief FreeRTOS `ProtocolTask` entry point (receives `vso_system_t *` via `pvParameters`).
 */
#pragma once

/**
 * @brief Drives host serial transport (USB-C CDC on silicon; USART1 in Renode), advances
 *        `vso_client_proto_t`, reacts to USB DTR/disconnect events, and updates status LED.
 * @param pvParameters Pointer to the root `vso_system_t` object tree.
 */
void vso_task_protocol(void *pvParameters);
