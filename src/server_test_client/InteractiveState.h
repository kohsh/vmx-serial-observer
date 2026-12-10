/**
 * @file InteractiveState.h
 * @ingroup vso_server_test_client
 * @brief UI state shared by the interactive runner, view and input handlers.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "MixerRows.h"

/* ==== Library Includes ==================================================== */
#include <vso/server_test_client/ClientModel.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <string>
#include <vector>

namespace vso::server_test_client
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

} // namespace vso::server_test_client
