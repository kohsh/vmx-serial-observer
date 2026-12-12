/**
 * @file client/main.c
 * @ingroup vmxdeck_client_firmware
 * @brief Embedded audio-mixer controller entry point (zero MCU or RTOS
 *        headers).
 *
 * Instantiates the single global object tree (`gVmxDeckSystem`), initializes
 * hardware and OS primitives through `vmxdeck::client_hal` and `vmxdeck::client_os`
 * factories, spawns the three decoupled tasks (`task_protocol`, `task_input`,
 * `task_display`), and starts the OS scheduler.
 */

/* ==== Application Includes ================================================ */
#include "board.h"
#include "system_context.h"
#include "tasks/task_display.h"
#include "tasks/task_input.h"
#include "tasks/task_protocol.h"

/* ==== Global Variables ==================================================== */

vmxDeckSystem_t gVmxDeckSystem = {0};

/* ==== Public Function Implementations ===================================== */

int
main
(
    void
)
{
    const vmxDeckBoardConfig_t    *pBoard     = vmxDeckBoardGetConfig();
    const vmxDeckBoardIrqTargets_t irqTargets = {
        .pTimebase   = &gVmxDeckSystem.timebase,
        .pSerialUart = &gVmxDeckSystem.devices.serialUart,
        .pDisplay    = &gVmxDeckSystem.devices.display,
        .pSerialUsb  = &gVmxDeckSystem.devices.serialUsb,
    };
    vmxDeckBoardBindIrqTargets(&irqTargets);
    vmxDeckHalTimebaseBind(&gVmxDeckSystem.timebase, &pBoard->timebase);

    if (!vmxDeckHalSystemInit())
    {
        vmxDeckHalSystemHalt();
    }

    if (!vmxDeckSystemInitPreScheduler(&gVmxDeckSystem))
    {
        vmxDeckSystemFatalHalt(
            &gVmxDeckSystem,
            "\r\n[VMX Deck][FATAL] System pre-scheduler init failed"
        );
    }

    gVmxDeckSystem.os.pProtocolTask = vmxDeckOsTaskCreate(
        &gVmxDeckSystem.os.api, vmxDeckTaskProtocol, "proto",
        VMXDECK_PROTO_TASK_STACK_WORDS, &gVmxDeckSystem,
        VMXDECK_PROTO_TASK_PRIORITY
    );
    gVmxDeckSystem.os.pInputTask = vmxDeckOsTaskCreate(
        &gVmxDeckSystem.os.api, vmxDeckTaskInput, "input",
        VMXDECK_INPUT_TASK_STACK_WORDS, &gVmxDeckSystem,
        VMXDECK_INPUT_TASK_PRIORITY
    );
    gVmxDeckSystem.os.pDisplayTask = vmxDeckOsTaskCreate(
        &gVmxDeckSystem.os.api, vmxDeckTaskDisplay, "display",
        VMXDECK_DISPLAY_TASK_STACK_WORDS, &gVmxDeckSystem,
        VMXDECK_DISPLAY_TASK_PRIORITY
    );

    if (gVmxDeckSystem.os.pProtocolTask == NULL ||
        gVmxDeckSystem.os.pInputTask == NULL ||
        gVmxDeckSystem.os.pDisplayTask == NULL)
    {
        vmxDeckSystemFatalHalt(
            &gVmxDeckSystem, "\r\n[VMX Deck][FATAL] OS task creation failed"
        );
    }

    vmxDeckOsStartScheduler(&gVmxDeckSystem.os.api);

    vmxDeckSystemFatalHalt(
        &gVmxDeckSystem, "\r\n[VMX Deck][FATAL] Scheduler returned"
    );
    return 0;
}
