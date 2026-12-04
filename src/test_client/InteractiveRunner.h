/**
 * @file InteractiveRunner.h
 * @ingroup vso_test_client
 * @brief Interactive FTXUI terminal front-end for `test_client`.
 */
#pragma once

#include <vso/test_client/ClientModel.h>
#include <vso/transport/TcpClientTransport.h>

#include <memory>

namespace vso::test_client
{

/**
 * @brief Runs `test_client` in interactive FTXUI fullscreen terminal mode.
 *
 * Displays live connection/wire telemetry, a navigable audio device/session mixer
 * with `vso_uq1_15_t` volumes and live peak meters, and a scrollable color-coded serial
 * protocol event feed.
 *
 * @param model        `ClientModel` state machine started once the FTXUI event loop is installed.
 * @param tcpTransport Optional `vso::transport::TcpClientTransport` handle enabling the `c` drop/reconnect toggle (nullptr in serial mode).
 * @return Process exit status (`EXIT_SUCCESS` or `EXIT_FAILURE`).
 */
int runInteractive(
    ClientModel                                          &model,
    std::shared_ptr<vso::transport::TcpClientTransport>   tcpTransport);

} // namespace vso::test_client
