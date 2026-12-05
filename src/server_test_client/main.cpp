/**
 * @file server_test_client/main.cpp
 * @ingroup vso_server_test_client
 * @brief Host mock client CLI entry point wiring `vso::server_test_client::ClientModel` to
 *        `vso::server_test_client::runInteractive()` or `vso::server_test_client::runHeadless()`.
 */
/* ==== Application Includes =============================================== */
#include "HeadlessRunner.h"
#include "InteractiveRunner.h"

#include <vso/server_test_client/ClientModel.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpClientTransport.h>

/* ==== Standard Library Includes ========================================== */
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

/* ==== Open Source Includes =============================================== */
#include <CLI/CLI.hpp>
#include <fmt/core.h>

namespace
{

bool
parseHostPort(const std::string &spec, std::string &outHost, uint16_t &outPort)
{
    const auto colon = spec.rfind(':');
    if (colon == std::string::npos)
    {
        return false;
    }

    const std::string hostPart = spec.substr(0u, colon);
    const std::string portPart = spec.substr(colon + 1u);
    if (hostPart.empty() || portPart.empty())
    {
        return false;
    }

    try
    {
        const unsigned long p = std::stoul(portPart);
        if ((p == 0ul) || (p > 65535ul))
        {
            return false;
        }
        outHost = hostPart;
        outPort = static_cast<uint16_t>(p);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

} // namespace

static int
throwableMain(int argc, char *argv[])
{
    CLI::App    cli{"vmx serial observer server_test_client v1.0"};
    std::string tcpEndpoint           = "127.0.0.1:9000";
    std::string serialPort;
    uint32_t    baudRate              = 115200u;
    uint16_t    peakSamplingPeriodMs  = 125u;
    uint32_t    pingIntervalMs        = 1000u;
    uint32_t    heartbeatTimeoutMs    = 3500u;
    bool        headless              = false;
    bool        noReconnect           = false;
    bool        logPeaks              = false;

    auto *tcpOpt    = cli.add_option("--tcp", tcpEndpoint, "Server TCP host:port (default: 127.0.0.1:9000)");
    auto *serialOpt = cli.add_option("-s,--serial", serialPort, "Serial device path (e.g. /dev/ttys*, COM4)");
    tcpOpt->excludes(serialOpt);

    cli.add_option("-b,--baud", baudRate, "Serial baud rate (default: 115200)");
    cli.add_option("-p,--peakSamplingPeriod", peakSamplingPeriodMs, "Requested peak sampling period in ms");
    cli.add_option("--pingInterval", pingIntervalMs, "Heartbeat PING interval in ms");
    cli.add_option("--heartbeatTimeout", heartbeatTimeoutMs, "Server heartbeat timeout in ms (0 disables)");
    cli.add_flag("--headless", headless, "Run in headless scripted CLI mode (stdout events, stdin commands)");
    cli.add_flag("--no-reconnect", noReconnect, "Disable automatic transport reconnect");
    cli.add_flag("--log-peaks", logPeaks, "Include PEAK_BATCH frames in protocol event log");

    CLI11_PARSE(cli, argc, argv);

    std::shared_ptr<vso::server_transport::ITransport>         transport;
    std::shared_ptr<vso::server_transport::TcpClientTransport> tcpTransport;

    if (!serialPort.empty())
    {
        vso::server_transport::SerialConfig cfg;
        cfg.port              = serialPort;
        cfg.baudRate          = baudRate;
        cfg.autoReconnect     = !noReconnect;
        cfg.reconnectInterval = std::chrono::milliseconds(300);
        transport             = std::make_shared<vso::server_transport::SerialTransport>(std::move(cfg));
    }
    else
    {
        std::string host;
        uint16_t    port = 0u;
        if (!parseHostPort(tcpEndpoint, host, port))
        {
            fmt::print(stderr, "Invalid --tcp endpoint '{}'; expected host:port (e.g. 127.0.0.1:9000)\n", tcpEndpoint);
            return EXIT_FAILURE;
        }
        tcpTransport = std::make_shared<vso::server_transport::TcpClientTransport>(
            host, port, !noReconnect, std::chrono::milliseconds(300));
        transport = tcpTransport;
    }

    vso::server_test_client::ClientModelConfig modelCfg;
    modelCfg.requestedPeakPeriodMs = peakSamplingPeriodMs;
    modelCfg.pingInterval          = std::chrono::milliseconds(pingIntervalMs);
    modelCfg.heartbeatTimeout      = std::chrono::milliseconds(heartbeatTimeoutMs);
    modelCfg.logPeakBatches        = logPeaks;

    vso::server_test_client::ClientModel model(transport, modelCfg);

    if (headless)
    {
        return vso::server_test_client::runHeadless(model, tcpTransport);
    }

    return vso::server_test_client::runInteractive(model, tcpTransport);
}

int
main(int argc, char *argv[])
{
    try
    {
        return throwableMain(argc, argv);
    }
    catch (const std::exception &e)
    {
        fmt::print(stderr, "{}\n", e.what());
    }
    catch (...)
    {
        fmt::print(stderr, "Unknown exception type caught. {}:{}\n", __FILE__, __LINE__);
    }

    return EXIT_FAILURE;
}
