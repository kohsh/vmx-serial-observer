/**
 * @file server/main.cpp
 * @ingroup vmxdeck_server
 * @brief Host daemon entry point: parses options, runs a
 *        `vmxdeck::host_service::ClientHost` on the shared
 *        `vmxdeck::mixer_host::MixerHost` (real or mock), then runs until a
 *        termination signal arrives.
 */

/* ==== Application Includes ================================================ */
#include "HostConfig.h"
#include "Logging.h"
#include "PortListing.h"
#include "ServerOptions.h"
#include "ShutdownSignal.h"

/* ==== Library Includes ==================================================== */
#include <fmt/core.h>
#include <vmxdeck/host_service/ClientHost.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/mixer_mock/MockVolumeMixer.h>
#include <vmxdeck/web_assets/WebAssets.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

/* ==== Forward Declarations ================================================ */

namespace
{

int runServer(const vmxdeck::server::ServerOptions &opts);

} // namespace

/* ==== Public Function Implementations ===================================== */

/**
 * @brief Process entry point.
 * @return `EXIT_SUCCESS` on clean shutdown, otherwise `EXIT_FAILURE` (or the
 *         CLI parser's exit code for `--help` and usage errors).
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
        const auto parsed = vmxdeck::server::parseServerOptions(
            argc, ppArgv, std::cout, std::cerr
        );
        if (!parsed.options.has_value())
        {
            return parsed.exitCode;
        }
        return runServer(*parsed.options);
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
runServer
(
    const vmxdeck::server::ServerOptions &opts
)
{
    using namespace vmxdeck::server;

    if (opts.bListPorts)
    {
        listSerialPorts();
        return EXIT_SUCCESS;
    }

    const ScopedLogGuard logGuard;
    std::mutex           logMutex;
    if (!opts.bQuiet)
    {
        installVmxLogHandler(logMutex, opts.bVerbose);
    }

    const auto pMixerHost =
        opts.bMockMixer
            ? std::make_shared<vmxdeck::mixer_host::MixerHost>(
                  std::make_shared<vmxdeck::mixer_mock::MockVolumeMixer>()
              )
            : vmxdeck::mixer_host::MixerHost::createSystem();

    std::function<void(const std::string &)> logFn;
    if (!opts.bQuiet)
    {
        logFn = [&logMutex](const std::string &line)
        {
            logServerLine(logMutex, line);
        };
    }
    vmxdeck::host_service::ClientHost host(
        pMixerHost, makeClientHostConfig(opts, std::move(logFn))
    );

    installShutdownHandlers();
    const bool bStarted = host.start();
    const auto snap     = host.snapshot();
    if (!bStarted)
    {
        for (const auto *pError : {&snap.tcp.error, &snap.web.error})
        {
            if (!pError->empty())
            {
                fmt::print(
                    stderr, "Failed to start server transport: {}\n", *pError
                );
            }
        }
        host.stop();
        removeShutdownHandlers();
        return EXIT_FAILURE;
    }
    if (snap.serial.state != vmxdeck::host_service::SerialSourceState::Off)
    {
        fmt::print("LISTENING {}\n", snap.serial.endpoint);
    }
    if (snap.tcp.state == vmxdeck::host_service::TcpSourceState::Listening)
    {
        fmt::print("LISTENING {}\n", snap.tcp.endpoint);
    }
    if (snap.web.state == vmxdeck::host_service::WebSourceState::Listening)
    {
        fmt::print("LISTENING {}\n", snap.web.endpoint);
        if (!vmxdeck::web_assets::hasWebClientModule())
        {
            fmt::print(
                stderr,
                "Note: built without the web client module; build the web "
                "preset, then this one, to serve a working page.\n"
            );
        }
    }
    (void)std::fflush(stdout);

    while (!isShutdownRequested())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    host.stop();
    removeShutdownHandlers();
    return EXIT_SUCCESS;
}

} // namespace
