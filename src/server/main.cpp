/* ==== Application Includes =============================================== */
#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>
#include <vso/transport/SerialTransport.h>
#include <vso/transport/TcpServerTransport.h>

/* ==== Standard Library Includes ========================================== */
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

/* ==== Open Source Includes =============================================== */
#include <CLI/CLI.hpp>
#include <fmt/core.h>
#include <vmx/VolumeMixer.h>

namespace
{

std::atomic<bool> g_stopRequested{false};

void
handleSignal(int /*sig*/)
{
    g_stopRequested.store(true, std::memory_order_release);
}

const char *
logLevelToString(vmx::LogLevel level)
{
    switch (level)
    {
    case vmx::LogLevel::Debug:   return "DEBUG";
    case vmx::LogLevel::Info:    return "INFO";
    case vmx::LogLevel::Warning: return "WARN";
    case vmx::LogLevel::Error:   return "ERROR";
    default:                     return "LOG";
    }
}

} // namespace

/* ==== Functions ========================================================== */
static int
throwableMain
(
    int     argc,
    char   *argv[]
)
{
    CLI::App     cli{"vmx serial observer host v1.0"};
    std::string  bindAddr                 = "127.0.0.1";
    uint16_t     tcpPort                  = 9000u;
    std::string  serialPort;
    uint32_t     baudRate                 = 115200u;
    uint16_t     peakSamplingPeriodMillis = 125u;
    uint32_t     heartbeatTimeoutMillis   = 3000u;
    bool         verbose                  = false;

    auto *tcpOpt    = cli.add_option("--tcp", tcpPort, "TCP port to listen on (0 for ephemeral port; default: 9000)");
    auto *serialOpt = cli.add_option("-s,--serial", serialPort, "Serial device path (e.g. /dev/cu.usbmodem*, COM3)");
    tcpOpt->excludes(serialOpt);

    cli.add_option("--bind", bindAddr, "TCP bind address (default: 127.0.0.1)");
    cli.add_option("-b,--baud", baudRate, "Serial baud rate (default: 115200)");
    cli.add_option("-p,--peakSamplingPeriod", peakSamplingPeriodMillis, "Default peak meter sampling period in ms; 0 disables sampling");
    cli.add_option("--heartbeatTimeout", heartbeatTimeoutMillis, "Client heartbeat timeout in ms; 0 disables timeout");
    cli.add_flag("-v,--verbose", verbose, "Enable diagnostic logging");

    CLI11_PARSE(cli, argc, argv);

    struct ScopedLogGuard
    {
        ~ScopedLogGuard() { vmx::setLogHandler(nullptr); }
    } logGuard;

    std::mutex logMutex;
    if (verbose)
    {
        vmx::setLogHandler(
            [&logMutex](vmx::LogLevel level, const std::string &component, const std::string &message)
            {
                std::lock_guard<std::mutex> lock(logMutex);
                fmt::print(stderr, "[vmx:{}][{}] {}\n", logLevelToString(level), component, message);
                std::fflush(stderr);
            });
    }

    // Build concrete transport (serial or localhost TCP)
    std::shared_ptr<vso::transport::ITransport> transport;
    if (!serialPort.empty())
    {
        vso::transport::SerialConfig cfg;
        cfg.port          = serialPort;
        cfg.baudRate      = baudRate;
        cfg.autoReconnect = true;
        transport         = std::make_shared<vso::transport::SerialTransport>(std::move(cfg));
    }
    else
    {
        transport = std::make_shared<vso::transport::TcpServerTransport>(bindAddr, tcpPort);
    }

    // Initialize VMX mixer, bridge, and protocol session
    std::shared_ptr<vmx::VolumeMixer> mixer = vmx::createVolumeMixer();
    auto bridge = std::make_shared<vso::server::VmxBridge>(mixer);

    vso::server::ServerSessionConfig sessionCfg;
    sessionCfg.defaultPeakPeriod = std::chrono::milliseconds(peakSamplingPeriodMillis);
    sessionCfg.heartbeatTimeout  = std::chrono::milliseconds(heartbeatTimeoutMillis);
    if (verbose)
    {
        sessionCfg.logCallback = [&logMutex](const std::string &line)
        {
            std::lock_guard<std::mutex> lock(logMutex);
            fmt::print(stderr, "[server] {}\n", line);
            std::fflush(stderr);
        };
    }

    vso::server::ServerSession session(transport, bridge, std::move(sessionCfg));

    g_stopRequested.store(false, std::memory_order_release);
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    if (!session.start())
    {
        fmt::print(stderr, "Failed to start server transport on {}\n", transport->endpointDescription());
        return EXIT_FAILURE;
    }

    // Emit machine-readable startup line (useful for scripts and --tcp 0 tests)
    fmt::print("LISTENING {}\n", transport->endpointDescription());
    std::fflush(stdout);

    while (!g_stopRequested.load(std::memory_order_acquire))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    session.stop();
    return EXIT_SUCCESS;
}

/**
 * @brief      Process entry point
 *
 * @param[in]  argc  The count of CLI arguments
 * @param      argv  The CLI arguments array
 *
 * @return     EXIT_SUCCESS on successful process termination
 *             EXIT_FAILURE if process terminates with error
 */
int
main
(
    int     argc,
    char   *argv[]
)
{
    try
    {
        return throwableMain(argc, argv);
    }
    catch(const std::exception &e)
    {
        fmt::print(stderr, "{}\n", e.what());
    }
    catch(...)
    {
        fmt::print(stderr, "Unknown exception type caught. {}:{}\n", __FILE__, __LINE__);
    }

    return EXIT_FAILURE;
}
