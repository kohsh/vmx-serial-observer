/**
 * @file InteractiveState.h
 * @ingroup vmxdeck_server_test_client
 * @brief UI state shared by the interactive runner, view and input handlers.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "MixerRows.h"

/* ==== Library Includes ==================================================== */
#include <vmxdeck/server_test_client/ClientModel.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <string>
#include <vector>

namespace vmxdeck::server_test_client
{

/** @brief Mutable interactive-mode UI state (owned by `runInteractive()`). */
struct InteractiveState
{
    bool                       bModelStarted = false;
    bool                       bStartFailed  = false;
    SelectionKey               selection;
    size_t                     selectedIndex         = 0U;
    bool                       bManuallyDisconnected = false;
    bool                       bLogFrozen            = false;
    std::vector<ProtocolEvent> frozenEvents;
    std::string                statusMessage =
        "UI ready — arrow keys adjust volume, 'h' simulates MCU reboot";
};

} // namespace vmxdeck::server_test_client
