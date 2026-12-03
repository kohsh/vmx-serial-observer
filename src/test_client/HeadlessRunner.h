#pragma once

#include <vso/test_client/ClientModel.h>
#include <vso/transport/TcpClientTransport.h>

#include <memory>

namespace vso::test_client
{

/**
 * @brief Runs test_client in headless/scripted mode: prints structured EVENT lines
 *        to stdout and reads line-based commands from stdin until EOF or 'quit'.
 */
int runHeadless(
    ClientModel                                          &model,
    std::shared_ptr<vso::transport::TcpClientTransport>   tcpTransport);

} // namespace vso::test_client
