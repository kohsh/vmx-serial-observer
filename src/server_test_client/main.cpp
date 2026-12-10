/**
 * @file server_test_client/main.cpp
 * @ingroup vso_server_test_client
 * @brief Host mock client CLI entry point wiring
 *        `vso::server_test_client::ClientModel` to
 *        `vso::server_test_client::runInteractive()` or
 *        `vso::server_test_client::runHeadless()`.
 */

/* ==== Application Includes ================================================ */
#include "HeadlessRunner.h"
#include "InteractiveRunner.h"
#include "TestClientOptions.h"

/* ==== Library Includes ==================================================== */
#include <fmt/core.h>
#include <vso/server_test_client/ClientModel.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpClientTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <utility>

/* ==== Forward Declarations ================================================ */

namespace
{

int runClient(const vso::server_test_client::TestClientOptions &opts);

} // namespace

/* ==== Public Function Implementations ===================================== */

/**
 * @brief Process entry point.
 * @return The selected runner's exit status, or the CLI parser's exit code
 *         for `--help`, usage errors and invalid `--tcp` endpoints.
 */
int
main
(
    int   argc,
    char *ppArgv[]
)
{
    try
    {
        const auto parsed = vso::server_test_client::parseTestClientOptions(
            argc, ppArgv, std::cout, std::cerr
        );
        if (!parsed.options.has_value())
        {
            return parsed.exitCode;
        }
        return runClient(*parsed.options);
    }
    catch (const std::exception &e)
    {
        fmt::print(stderr, "{}\n", e.what());
    }
    catch (...)
    {
        fmt::print(
            stderr, "Unknown exception type caught. {}:{}\n", __FILE__, __LINE__
        );
    }

    return EXIT_FAILURE;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

int
runClient
(
    const vso::server_test_client::TestClientOptions &opts
)
{
    std::shared_ptr<vso::server_transport::ITransport>         pTransport;
    std::shared_ptr<vso::server_transport::TcpClientTransport> pTcpTransport;

    if (!opts.serialPort.empty())
    {
        vso::server_transport::SerialConfig cfg;
        cfg.port              = opts.serialPort;
        cfg.baudRate          = opts.baudRate;
        cfg.bAutoReconnect    = !opts.bNoReconnect;
        cfg.reconnectInterval = std::chrono::milliseconds(300);
        pTransport = std::make_shared<vso::server_transport::SerialTransport>(
            std::move(cfg)
        );
    }
    else
    {
        pTcpTransport =
            std::make_shared<vso::server_transport::TcpClientTransport>(
                opts.tcpHost, opts.tcpPort, !opts.bNoReconnect,
                std::chrono::milliseconds(300)
            );
        pTransport = pTcpTransport;
    }

    vso::server_test_client::ClientModelConfig modelCfg;
    modelCfg.requestedPeakPeriodMs = opts.peakSamplingPeriodMs;
    modelCfg.pingInterval = std::chrono::milliseconds(opts.pingIntervalMs);
    modelCfg.heartbeatTimeout =
        std::chrono::milliseconds(opts.heartbeatTimeoutMs);
    modelCfg.bLogPeakBatches = opts.bLogPeaks;

    vso::server_test_client::ClientModel model(pTransport, modelCfg);

    if (opts.bHeadless)
    {
        return vso::server_test_client::runHeadless(model, pTcpTransport);
    }

    return vso::server_test_client::runInteractive(model, pTcpTransport);
}

} // namespace
