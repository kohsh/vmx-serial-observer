/**
 * @file task_input.h
 * @ingroup vso_client_firmware
 * @brief FreeRTOS `InputTask` entry point (receives `vso_system_t *` via `pvParameters`).
 */
#pragma once

/**
 * @brief Polls both rotary encoder devices at 100 Hz and queues semantic input events.
 * @param pvParameters Pointer to the root `vso_system_t` object tree.
 */
void vso_task_input(void *pvParameters);
