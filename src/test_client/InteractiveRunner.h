/**
 * @file InteractiveRunner.h
 * @ingroup vso_test_client
 * @brief Interactive FTXUI terminal front-end (`vso::test_client::runInteractive()`) for `test_client/main.cpp`.
 */
#pragma once

#include <vso/test_client/ClientModel.h>
#include <vso/transport/TcpClientTransport.h>

#include <memory>

namespace vso::test_client
{

/**
 * @brief Runs `test_client/main.cpp` in interactive FTXUI fullscreen terminal mode.
 *
 * Displays live connection/wire telemetry (`ClientStats`), a navigable audio device/session
 * mixer (`DeviceInfo` / `SessionInfo`) with `vso_uq1_15_t` volumes and live peak meters, and
 * a scrollable color-coded serial protocol event feed (`ProtocolEvent`).
 *
 * @param model        `ClientModel` state machine started once the FTXUI event loop is installed.
 * @param tcpTransport Optional `vso::transport::TcpClientTransport` handle enabling the interactive
 *                     `vso::transport::TcpClientTransport::disconnect()` /
 *                     `vso::transport::TcpClientTransport::reconnect()` toggle (nullptr in serial mode).
 * @return Process exit status (`0` on success, non-zero on startup failure).
 */
int runInteractive(
    ClientModel                                          &model,
    std::shared_ptr<vso::transport::TcpClientTransport>   tcpTransport);

} // namespace vso::test_client
