#pragma once

#include <vso/test_client/ClientModel.h>
#include <vso/transport/TcpClientTransport.h>

#include <memory>

namespace vso::test_client
{

/**
 * @brief Runs test_client in interactive FTXUI terminal mode with live audio
 *        devices/sessions, peak meters, transport telemetry, and a live
 *        serial protocol event log.
 */
int runInteractive(
    ClientModel                                          &model,
    std::shared_ptr<vso::transport::TcpClientTransport>   tcpTransport);

} // namespace vso::test_client
