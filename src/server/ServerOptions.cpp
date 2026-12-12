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

namespace vmxdeck::server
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
    CLI::App      cli{"VMX Deck host v1.0"};

    const auto *pTcpOpt = cli.add_option(
        "--tcp", opts.tcpPort,
        "Serve TCP clients on this port (0 for an ephemeral port; e.g. --tcp "
        "9000)"
    );
    const auto *pSerialOpt = cli.add_option(
        "-s,--serial", opts.serialPort,
        "Serve a serial device path (e.g. /dev/cu.usbmodem*, COM3) or 'auto' "
        "for every VMX Deck device (default when neither --tcp nor --serial is "
        "given; may be combined with --tcp)"
    );

    const auto *pWebOpt =
        cli.add_option(
               "--web", opts.webPort,
               "Serve the web mixer page and browser clients over HTTP and "
               "WebSocket, on this port (default: 8080; 0 for an ephemeral "
               "port). Reachable from the local network; see --web-bind"
        )
            ->expected(0, 1)
            // A bare --web takes this, not an empty value.
            ->default_str("8080");
    cli.add_option(
        "--web-bind", opts.webBindAddr,
        "Web mixer bind address (default: 0.0.0.0, the local network; "
        "127.0.0.1 keeps it on this host)"
    );

    cli.add_option(
        "--bind", opts.bindAddr, "TCP bind address (default: 127.0.0.1)"
    );
    cli.add_option(
        "--max-clients", opts.maxClients,
        "Most TCP clients served at once (default: 8)"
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
        "List detected serial/USB-C ports and VMX Deck auto-detect scores, "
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

    opts.bServeTcp    = pTcpOpt->count() > 0U;
    opts.bServeWeb    = pWebOpt->count() > 0U;
    opts.bServeSerial = (pSerialOpt->count() > 0U) || !opts.bServeTcp;
    if (opts.serialPort == "auto")
    {
        opts.serialPort.clear();
    }

    return {.options = opts, .exitCode = 0};
}

} // namespace vmxdeck::server
