/**
 * @file InteractiveRunner.h
 * @ingroup vso_server_test_client
 * @brief Interactive FTXUI terminal front-end
 *        (`vso::server_test_client::runInteractive()`) for
 *        `server_test_client/main.cpp`.
 */
#pragma once

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <vso/server_test_client/ClientModel.h>
#include <vso/server_transport/TcpClientTransport.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <memory>

namespace vso::server_test_client
{

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

/**
 * @brief Runs `server_test_client/main.cpp` in interactive FTXUI fullscreen
 *        terminal mode.
 *
 * Displays live connection/wire telemetry (`ClientStats`), a navigable audio
 * device/session mixer (`DeviceInfo` / `SessionInfo`) with `vsoUq115_t`
 * volumes and live peak meters, and a scrollable color-coded serial protocol
 * event feed (`ProtocolEvent`).
 *
 * @param model         `ClientModel` state machine started once the FTXUI event
 *                      loop is installed.
 * @param pTcpTransport Optional `vso::server_transport::TcpClientTransport`
 *                      handle enabling the interactive
 *                      `vso::server_transport::TcpClientTransport::disconnect()`
 *                      /
 *                      `vso::server_transport::TcpClientTransport::reconnect()`
 *                      toggle (nullptr in serial mode).
 * @return Process exit status (`0` on success, non-zero on startup failure).
 */
int runInteractive(
    ClientModel &model,
    const std::shared_ptr<vso::server_transport::TcpClientTransport>
        &pTcpTransport);

} // namespace vso::server_test_client
