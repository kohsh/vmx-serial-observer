/**
 * @file ServerOptions.cpp
 * @brief `server` command-line parsing (the only CLI11 user in `server`).
 */

/* ==== Application Includes ================================================ */
#include "ServerOptions.h"

/* ==== Library Includes ==================================================== */
#include <CLI/CLI.hpp>

/* ==== Standard Library Includes =========================================== */
#include <ostream>

namespace vso::server
{

/* ==== Public Function Implementations ===================================== */

ServerOptionsParseResult
parseServerOptions
(
    int                argc,
    const char *const *ppArgv,
    std::ostream      &out,
    std::ostream      &err
)
{
    ServerOptions opts;
    CLI::App      cli{"vmx serial observer host v1.0"};

    auto *pTcpOpt = cli.add_option(
        "--tcp", opts.tcpPort,
        "TCP port to listen on (0 for ephemeral port; e.g. --tcp 9000)"
    );
    auto *pSerialOpt = cli.add_option(
        "-s,--serial", opts.serialPort,
        "Serial device path (e.g. /dev/cu.usbmodem*, COM3) or 'auto' (default "
        "when neither --tcp nor --serial is given)"
    );
    pTcpOpt->excludes(pSerialOpt);

    cli.add_option(
        "--bind", opts.bindAddr, "TCP bind address (default: 127.0.0.1)"
    );
    cli.add_option(
        "-b,--baud", opts.baudRate, "Serial baud rate (default: 115200)"
    );
    cli.add_option(
        "-p,--peakSamplingPeriod", opts.peakSamplingPeriodMs,
        "Default peak meter sampling period in ms; 0 disables "
        "sampling"
    );
    cli.add_option(
        "--heartbeatTimeout", opts.heartbeatTimeoutMs,
        "Client heartbeat timeout in ms; 0 disables timeout"
    );
    cli.add_flag(
        "--mock-mixer", opts.bMockMixer,
        "Use synthetic mock audio devices/sessions instead of OS mixer"
    );
    cli.add_flag(
        "--list-ports", opts.bListPorts,
        "List detected serial/USB-C ports and VSO auto-detect scores, "
        "then exit"
    );
    cli.add_flag("-v,--verbose", opts.bVerbose, "Include vmx DEBUG logs");
    cli.add_flag(
        "-q,--quiet", opts.bQuiet, "Suppress live server & vmx diagnostic logs"
    );

    try
    {
        cli.parse(argc, ppArgv);
    }
    catch (const CLI::ParseError &e)
    {
        return {.options = std::nullopt, .exitCode = cli.exit(e, out, err)};
    }

    if (pTcpOpt->count() > 0U)
    {
        opts.transportMode = TransportMode::Tcp;
    }
    else if (opts.serialPort.empty() || (opts.serialPort == "auto"))
    {
        opts.transportMode = TransportMode::AutoSerial;
    }
    else
    {
        opts.transportMode = TransportMode::SerialPort;
    }

    return {.options = opts, .exitCode = 0};
}

} // namespace vso::server
