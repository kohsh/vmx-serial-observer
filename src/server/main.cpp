/**
 * @file server/main.cpp
 * @ingroup vso_server
 * @brief Host daemon entry point: parses options, wires the transport, the
 *        vmx mixer, `vso::server::VmxBridge` and `vso::server::ServerSession`,
 *        then runs until a termination signal arrives.
 */

/* ==== Application Includes ================================================ */
#include "Logging.h"
#include "ServerOptions.h"
#include "ShutdownSignal.h"
#include "TransportFactory.h"

#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>

/* ==== Library Includes ==================================================== */
#include <fmt/core.h>
#include <vso/mixer_host/MixerHost.h>
#include <vso/mixer_mock/MockVolumeMixer.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>

/* ==== Forward Declarations ================================================ */

namespace
{

int runServer(const vso::server::ServerOptions &opts);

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
        const auto parsed =
            vso::server::parseServerOptions(argc, ppArgv, std::cout, std::cerr);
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
    const vso::server::ServerOptions &opts
)
{
    using namespace vso::server;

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

    const auto pTransport = createTransport(opts, logMutex);
    // The one mixer this process observes; every consumer shares it.
    const auto pMixerHost =
        opts.bMockMixer
            ? std::make_shared<vso::mixer_host::MixerHost>(
                  std::make_shared<vso::mixer_mock::MockVolumeMixer>()
              )
            : vso::mixer_host::MixerHost::createSystem();

    ServerSessionConfig sessionCfg;
    sessionCfg.defaultPeakPeriod =
        std::chrono::milliseconds(opts.peakSamplingPeriodMs);
    sessionCfg.heartbeatTimeout =
        std::chrono::milliseconds(opts.heartbeatTimeoutMs);
    if (!opts.bQuiet)
    {
        sessionCfg.logCallback = [&logMutex](const std::string &line)
        {
            logServerLine(logMutex, line);
        };
    }

    ServerSession session(
        pTransport, std::make_shared<VmxBridge>(pMixerHost),
        std::move(sessionCfg)
    );

    installShutdownHandlers();
    if (!session.start())
    {
        fmt::print(
            stderr, "Failed to start server transport on {}\n",
            pTransport->endpointDescription()
        );
        removeShutdownHandlers();
        return EXIT_FAILURE;
    }

    // Machine-readable startup line (used by scripts and `--tcp 0` tests).
    if (!opts.bQuiet)
    {
        logServerLine(
            logMutex,
            "ServerSession started on " + pTransport->endpointDescription()
        );
    }
    fmt::print("LISTENING {}\n", pTransport->endpointDescription());
    (void)std::fflush(stdout);

    while (!isShutdownRequested())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    session.stop();
    removeShutdownHandlers();
    return EXIT_SUCCESS;
}

} // namespace
