/**
 * @file server_test_client/main.cpp
 * @ingroup vso_server_test_client
 * @brief Host mock client CLI entry point wiring
 *        `vso::server_test_client::ClientModel` to
 *        `vso::server_test_client::runInteractive()` or
 *        `vso::server_test_client::runHeadless()`.
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include "HeadlessRunner.h"
#include "InteractiveRunner.h"

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <CLI/CLI.hpp>
#include <fmt/core.h>
#include <vso/server_test_client/ClientModel.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpClientTransport.h>

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>
#include <utility>

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

namespace
{

bool parseHostPort(const std::string &spec, std::string &outHost,
                   uint16_t &outPort);
int  throwableMain(int argc, char *ppArgv[]);

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

int main(int argc, char *ppArgv[])
{
    try
    {
        return throwableMain(argc, ppArgv);
    }
    catch (const std::exception &e)
    {
        fmt::print(stderr, "{}\n", e.what());
    }
    catch (...)
    {
        fmt::print(stderr, "Unknown exception type caught. {}:{}\n", __FILE__,
                   __LINE__);
    }

    return EXIT_FAILURE;
}

/* ========================================================================== */
/* Static Function Implementations                                            */
/* ========================================================================== */

namespace
{

bool parseHostPort(const std::string &spec, std::string &outHost,
                   uint16_t &outPort)
{
    const auto colon = spec.rfind(':');
    if (colon == std::string::npos)
    {
        return false;
    }

    const std::string hostPart = spec.substr(0U, colon);
    const std::string portPart = spec.substr(colon + 1U);
    if (hostPart.empty() || portPart.empty())
    {
        return false;
    }

    try
    {
        const unsigned long portNum = std::stoul(portPart);
        if ((portNum == 0UL) || (portNum > 65535UL))
        {
            return false;
        }
        outHost = hostPart;
        outPort = static_cast<uint16_t>(portNum);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

int throwableMain(int argc, char *ppArgv[])
{
    CLI::App    cli{"vmx serial observer server_test_client v1.0"};
    std::string tcpEndpoint = "127.0.0.1:9000";
    std::string serialPort;
    uint32_t    baudRate             = 115200U;
    uint16_t    peakSamplingPeriodMs = 125U;
    uint32_t    pingIntervalMs       = 1000U;
    uint32_t    heartbeatTimeoutMs   = 3500U;
    bool        bHeadless            = false;
    bool        bNoReconnect         = false;
    bool        bLogPeaks            = false;

    auto *pTcpOpt = cli.add_option(
        "--tcp", tcpEndpoint, "Server TCP host:port (default: 127.0.0.1:9000)");
    auto *pSerialOpt =
        cli.add_option("-s,--serial", serialPort,
                       "Serial device path (e.g. /dev/ttys*, COM4)");
    pTcpOpt->excludes(pSerialOpt);

    cli.add_option("-b,--baud", baudRate, "Serial baud rate (default: 115200)");
    cli.add_option("-p,--peakSamplingPeriod", peakSamplingPeriodMs,
                   "Requested peak sampling period in ms");
    cli.add_option("--pingInterval", pingIntervalMs,
                   "Heartbeat PING interval in ms");
    cli.add_option("--heartbeatTimeout", heartbeatTimeoutMs,
                   "Server heartbeat timeout in ms (0 disables)");
    cli.add_flag("--headless", bHeadless,
                 "Run in headless scripted CLI mode (stdout events, stdin "
                 "commands)");
    cli.add_flag("--no-reconnect", bNoReconnect,
                 "Disable automatic transport reconnect");
    cli.add_flag("--log-peaks", bLogPeaks,
                 "Include PEAK_BATCH frames in protocol event log");

    CLI11_PARSE(cli, argc, ppArgv);

    std::shared_ptr<vso::server_transport::ITransport>         pTransport;
    std::shared_ptr<vso::server_transport::TcpClientTransport> pTcpTransport;

    if (!serialPort.empty())
    {
        vso::server_transport::SerialConfig cfg;
        cfg.port              = serialPort;
        cfg.baudRate          = baudRate;
        cfg.bAutoReconnect    = !bNoReconnect;
        cfg.reconnectInterval = std::chrono::milliseconds(300);
        pTransport = std::make_shared<vso::server_transport::SerialTransport>(
            std::move(cfg));
    }
    else
    {
        std::string host;
        uint16_t    port = 0U;
        if (!parseHostPort(tcpEndpoint, host, port))
        {
            fmt::print(stderr,
                       "Invalid --tcp endpoint '{}'; expected host:port (e.g. "
                       "127.0.0.1:9000)\n",
                       tcpEndpoint);
            return EXIT_FAILURE;
        }
        pTcpTransport =
            std::make_shared<vso::server_transport::TcpClientTransport>(
                host, port, !bNoReconnect, std::chrono::milliseconds(300));
        pTransport = pTcpTransport;
    }

    vso::server_test_client::ClientModelConfig modelCfg;
    modelCfg.requestedPeakPeriodMs = peakSamplingPeriodMs;
    modelCfg.pingInterval          = std::chrono::milliseconds(pingIntervalMs);
    modelCfg.heartbeatTimeout = std::chrono::milliseconds(heartbeatTimeoutMs);
    modelCfg.bLogPeakBatches  = bLogPeaks;

    vso::server_test_client::ClientModel model(pTransport, modelCfg);

    if (bHeadless)
    {
        return vso::server_test_client::runHeadless(model, pTcpTransport);
    }

    return vso::server_test_client::runInteractive(model, pTcpTransport);
}

} // namespace
