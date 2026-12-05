/**
 * @file HeadlessRunner.h
 * @ingroup vso_server_test_client
 * @brief Scripted stdin/stdout runner (`vso::server_test_client::runHeadless()`) for `server_test_client/main.cpp`.
 */
#pragma once

#include <vso/server_test_client/ClientModel.h>
#include <vso/server_transport/TcpClientTransport.h>

#include <memory>

namespace vso::server_test_client
{

/**
 * @brief Runs `server_test_client/main.cpp` in headless/scripted mode.
 *
 * Emits structured `EVENT` lines on stdout and processes line-based commands
 * on stdin until EOF or quit.
 *
 * @param model        `ClientModel` state machine to start and drive.
 * @param tcpTransport Optional `vso::server_transport::TcpClientTransport` handle enabling
 *                     `vso::server_transport::TcpClientTransport::disconnect()` and
 *                     `vso::server_transport::TcpClientTransport::reconnect()` commands (nullptr in serial mode).
 * @return Process exit status (`0` on success, non-zero on startup failure).
 */
int runHeadless(
    ClientModel                                          &model,
    std::shared_ptr<vso::server_transport::TcpClientTransport>   tcpTransport);

} // namespace vso::server_test_client
