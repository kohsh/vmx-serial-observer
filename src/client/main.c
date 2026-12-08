/**
 * @file client/main.c
 * @ingroup vso_client_firmware
 * @brief Embedded audio-mixer controller entry point (zero MCU or RTOS
 *        headers).
 *
 * Instantiates the single global object tree (`gVsoSystem`), initializes
 * hardware and OS primitives through `vso::client_hal` and `vso::client_os`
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

vsoSystem_t gVsoSystem = {0};

/* ==== Public Function Implementations ===================================== */

int
main
(
    void
)
{
    const vsoBoardConfig_t    *pBoard     = vsoBoardGetConfig();
    const vsoBoardIrqTargets_t irqTargets = {
        .pTimebase   = &gVsoSystem.timebase,
        .pSerialUart = &gVsoSystem.devices.serialUart,
        .pDisplay    = &gVsoSystem.devices.display,
        .pSerialUsb  = &gVsoSystem.devices.serialUsb,
    };
    vsoBoardBindIrqTargets(&irqTargets);
    vsoHalTimebaseBind(&gVsoSystem.timebase, &pBoard->timebase);

    if (!vsoHalSystemInit())
    {
        vsoHalSystemHalt();
    }

    if (!vsoSystemInitPreScheduler(&gVsoSystem))
    {
        vsoSystemFatalHalt(
            &gVsoSystem, "\r\n[VSO][FATAL] System pre-scheduler init failed"
        );
    }

    gVsoSystem.os.pProtocolTask = vsoOsTaskCreate(
        &gVsoSystem.os.api, vsoTaskProtocol, "proto",
        VSO_PROTO_TASK_STACK_WORDS, &gVsoSystem, VSO_PROTO_TASK_PRIORITY
    );
    gVsoSystem.os.pInputTask = vsoOsTaskCreate(
        &gVsoSystem.os.api, vsoTaskInput, "input", VSO_INPUT_TASK_STACK_WORDS,
        &gVsoSystem, VSO_INPUT_TASK_PRIORITY
    );
    gVsoSystem.os.pDisplayTask = vsoOsTaskCreate(
        &gVsoSystem.os.api, vsoTaskDisplay, "display",
        VSO_DISPLAY_TASK_STACK_WORDS, &gVsoSystem, VSO_DISPLAY_TASK_PRIORITY
    );

    if (gVsoSystem.os.pProtocolTask == NULL ||
        gVsoSystem.os.pInputTask == NULL || gVsoSystem.os.pDisplayTask == NULL)
    {
        vsoSystemFatalHalt(
            &gVsoSystem, "\r\n[VSO][FATAL] OS task creation failed"
        );
    }

    vsoOsStartScheduler(&gVsoSystem.os.api);

    vsoSystemFatalHalt(&gVsoSystem, "\r\n[VSO][FATAL] Scheduler returned");
    return 0;
}
