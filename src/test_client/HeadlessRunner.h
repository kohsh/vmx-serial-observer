/**
 * @file HeadlessRunner.h
 * @ingroup vso_test_client
 * @brief Scripted stdin/stdout runner (`vso::test_client::runHeadless()`) for `test_client/main.cpp`.
 */
#pragma once

#include <vso/test_client/ClientModel.h>
#include <vso/transport/TcpClientTransport.h>

#include <memory>

namespace vso::test_client
{

/**
 * @brief Runs `test_client/main.cpp` in headless/scripted mode.
 *
 * Emits structured `EVENT` lines on stdout and processes line-based commands
 * on stdin until EOF or quit.
 *
 * @param model        `ClientModel` state machine to start and drive.
 * @param tcpTransport Optional `vso::transport::TcpClientTransport` handle enabling
 *                     `vso::transport::TcpClientTransport::disconnect()` and
 *                     `vso::transport::TcpClientTransport::reconnect()` commands (nullptr in serial mode).
 * @return Process exit status (`0` on success, non-zero on startup failure).
 */
int runHeadless(
    ClientModel                                          &model,
    std::shared_ptr<vso::transport::TcpClientTransport>   tcpTransport);

} // namespace vso::test_client
