/**
 * @file HeadlessRunner.h
 * @ingroup vso_test_client
 * @brief Scripted stdin/stdout runner for `test_client --headless` and automated CI tests.
 */
#pragma once

#include <vso/test_client/ClientModel.h>
#include <vso/transport/TcpClientTransport.h>

#include <memory>

namespace vso::test_client
{

/**
 * @brief Runs `test_client` in headless/scripted mode.
 *
 * Emits structured `EVENT ...` lines on `stdout` and processes line-based commands
 * on `stdin` until EOF or `quit`.
 *
 * @param model        `ClientModel` state machine to start and drive.
 * @param tcpTransport Optional `vso::transport::TcpClientTransport` handle enabling `disconnect`/`reconnect` commands (nullptr in serial mode).
 * @return Process exit status (`EXIT_SUCCESS` or `EXIT_FAILURE`).
 */
int runHeadless(
    ClientModel                                          &model,
    std::shared_ptr<vso::transport::TcpClientTransport>   tcpTransport);

} // namespace vso::test_client
