/**
 * @file InteractiveInput.h
 * @ingroup vmxdeck_server_test_client
 * @brief Key handling for the interactive `server_test_client`.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "InteractiveState.h"

/* ==== Library Includes ==================================================== */
#include <ftxui/component/event.hpp>
#include <vmxdeck/server_test_client/ClientModel.h>
#include <vmxdeck/server_transport/TcpClientTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <memory>

namespace vmxdeck::server_test_client
{

/**
 * @brief Handles selection movement and volume/mute keys.
 * @param event Key event from FTXUI.
 * @param model Client model the volume/mute commands are sent through.
 * @param ui    Interactive state holding the selection and status line.
 * @return True when @p event was consumed.
 */
bool handleNavigationEvent(
    const ftxui::Event &event,
    ClientModel        &model,
    InteractiveState   &ui
);

/**
 * @brief Handles command keys (peak period, log freeze, reboot simulation,
 *        TCP connect/disconnect).
 * @param event         Key event from FTXUI.
 * @param model         Client model the commands are sent through.
 * @param pTcpTransport TCP transport for the connect toggle; nullptr in serial
 *                      mode.
 * @param ui            Interactive state holding the status line and log
 *                      freeze.
 * @return True when @p event was consumed.
 */
bool handleCommandEvent(
    const ftxui::Event &event,
    ClientModel        &model,
    const std::shared_ptr<vmxdeck::server_transport::TcpClientTransport>
                     &pTcpTransport,
    InteractiveState &ui
);

} // namespace vmxdeck::server_test_client
