/**
 * @file TestClientOptions.cpp
 * @brief `server_test_client` command-line parsing (the only CLI11 user in
 *        `server_test_client`).
 */

/* ==== Application Includes ================================================ */
#include "TestClientOptions.h"

/* ==== Library Includes ==================================================== */
#include <CLI/CLI.hpp>

/* ==== Standard Library Includes =========================================== */
#include <cstdlib>
#include <ostream>

namespace vso::server_test_client
{

/* ==== Public Function Implementations ===================================== */

bool
parseHostPort
(
    const std::string &spec,
    std::string       &outHost,
    uint16_t          &outPort
)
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

TestClientOptionsParseResult
parseTestClientOptions
(
    int                argc,
    const char *const *ppArgv,
    std::ostream      &out,
    std::ostream      &err
)
{
    CLI::App          cli{"vmx serial observer server_test_client v1.0"};
    TestClientOptions opts;
    std::string       tcpEndpoint = "127.0.0.1:9000";

    auto *pTcpOpt = cli.add_option(
        "--tcp", tcpEndpoint, "Server TCP host:port (default: 127.0.0.1:9000)"
    );
    auto *pSerialOpt = cli.add_option(
        "-s,--serial", opts.serialPort,
        "Serial device path (e.g. /dev/ttys*, COM4)"
    );
    pTcpOpt->excludes(pSerialOpt);

    cli.add_option(
        "-b,--baud", opts.baudRate, "Serial baud rate (default: 115200)"
    );
    cli.add_option(
        "-p,--peakSamplingPeriod", opts.peakSamplingPeriodMs,
        "Requested peak sampling period in ms"
    );
    cli.add_option(
        "--pingInterval", opts.pingIntervalMs, "Heartbeat PING interval in ms"
    );
    cli.add_option(
        "--heartbeatTimeout", opts.heartbeatTimeoutMs,
        "Server heartbeat timeout in ms (0 disables)"
    );
    cli.add_flag(
        "--headless", opts.bHeadless,
        "Run in headless scripted CLI mode (stdout events, stdin "
        "commands)"
    );
    cli.add_flag(
        "--no-reconnect", opts.bNoReconnect,
        "Disable automatic transport reconnect"
    );
    cli.add_flag(
        "--log-peaks", opts.bLogPeaks,
        "Include PEAK_BATCH frames in protocol event log"
    );

    try
    {
        cli.parse(argc, ppArgv);
    }
    catch (const CLI::ParseError &e)
    {
        return {.options = std::nullopt, .exitCode = cli.exit(e, out, err)};
    }

    if (opts.serialPort.empty() &&
        !parseHostPort(tcpEndpoint, opts.tcpHost, opts.tcpPort))
    {
        err << "Invalid --tcp endpoint '" << tcpEndpoint
            << "'; expected host:port (e.g. 127.0.0.1:9000)\n";
        return {.options = std::nullopt, .exitCode = EXIT_FAILURE};
    }

    return {.options = opts, .exitCode = 0};
}

} // namespace vso::server_test_client
