/**
 * @file InteractiveView.h
 * @ingroup vmxdeck_server_test_client
 * @brief FTXUI panels rendered by the interactive `server_test_client`.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "MixerRows.h"

/* ==== Library Includes ==================================================== */
#include <ftxui/dom/elements.hpp>
#include <vmxdeck/server_test_client/ClientModel.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <string>
#include <vector>

namespace vmxdeck::server_test_client
{

/** @brief Connection state, endpoint and wire statistics bar. */
ftxui::Element
renderHeader(const ClientSnapshot &snap, bool bManuallyDisconnected);

/** @brief Device/session mixer with volumes, mute state and peak meters. */
ftxui::Element renderMixerPanel(
    const ClientSnapshot        &snap,
    const std::vector<MixerRow> &rows,
    size_t                       selectedIndex
);

/** @brief Scrollable, colour-coded protocol event log. */
ftxui::Element
renderProtocolLogPanel(const ClientSnapshot &snap, bool bLogFrozen);

/** @brief Key help and the latest status message. */
ftxui::Element
renderFooter(const std::string &statusMessage, bool bHasTcpTransport);

} // namespace vmxdeck::server_test_client
