/**
 * @file server/main.cpp
 * @ingroup vso_server
 * @brief Host daemon CLI entry point wiring `vso::server::VmxBridge` and
 *        `vso::server::ServerSession` to
 *        `vso::server_transport::TcpServerTransport` or
 *        `vso::server_transport::SerialTransport` (plus `--mock-mixer`).
 */

/* ========================================================================== */
/* Application Includes                                                       */
/* ========================================================================== */
#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>

/* ========================================================================== */
/* Library Includes                                                           */
/* ========================================================================== */
#include <CLI/CLI.hpp>
#include <fmt/core.h>
#include <vmx/VolumeMixer.h>
#include <vso/server_transport/SerialDiscovery.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpServerTransport.h>

/* ========================================================================== */
/* System Includes                                                            */
/* ========================================================================== */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

/* ========================================================================== */
/* Standard Library Includes                                                  */
/* ========================================================================== */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

/* ========================================================================== */
/* Internal Types                                                             */
/* ========================================================================== */

namespace
{

std::atomic<bool> bStopRequested{false};

class MockAudioSession final : public vmx::AudioSession
{
  public:
    MockAudioSession(std::string name, uint32_t pid, float vol, bool bMuted)
    {
        updateName(std::move(name));
        updateProcessId(pid);
        updateState(State::Active);
        updateVolume(vol);
        updateMute(bMuted);
        updateControlCapability(ControlCapability::Full);
    }

    bool changeVolume(float volume) override
    {
        updateVolume(std::clamp(volume, 0.0F, 1.0F));
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        updateMute(bMuted);
        return true;
    }

    void tickPeak(float phase)
    {
        const float level =
            isMuted() ? 0.0F : (0.5F + (0.45F * std::sin(phase))) * getVolume();
        updatePeakSample(std::clamp(level, 0.0F, 1.0F));
    }
};

class MockAudioDevice final : public vmx::AudioDevice
{
  public:
    MockAudioDevice(std::string name, bool bIsDefault, float vol, bool bMuted)
    {
        updateName(std::move(name));
        updateState(State::Active);
        updateDefault(bIsDefault);
        updateVolume(vol);
        updateMute(bMuted);
    }

    bool changeVolume(float volume) override
    {
        updateVolume(std::clamp(volume, 0.0F, 1.0F));
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        updateMute(bMuted);
        return true;
    }

    void addMockSession(const std::string                &id,
                        std::shared_ptr<MockAudioSession> pSess)
    {
        addSession(id, std::move(pSess));
    }

    void tickPeak(float phase)
    {
        const float level =
            isMuted() ? 0.0F : (0.4F + (0.5F * std::sin(phase))) * getVolume();
        updatePeakSample(std::clamp(level, 0.0F, 1.0F));
    }
};

class MockVolumeMixer final : public vmx::VolumeMixer
{
  public:
    MockVolumeMixer()
    {
        m_pDev1  = std::make_shared<MockAudioDevice>("Mock Speakers", true,
                                                     0.75F, false);
        m_pDev2  = std::make_shared<MockAudioDevice>("Mock Headphones", false,
                                                     0.50F, false);
        m_pSess1 = std::make_shared<MockAudioSession>("Mock Music", 1001U,
                                                      0.80F, false);
        m_pSess2 = std::make_shared<MockAudioSession>("Mock Browser", 2002U,
                                                      0.60F, false);

        m_pDev1->addMockSession("mock-music", m_pSess1);
        m_pDev1->addMockSession("mock-browser", m_pSess2);
        addDevice("mock-speakers", m_pDev1);
        addDevice("mock-headphones", m_pDev2);

        m_peakThread = std::thread([this] { peakLoop(); });
    }

    ~MockVolumeMixer() override
    {
        try
        {
            {
                const std::scoped_lock lock(m_mutex);
                m_bStopping = true;
            }
            m_cv.notify_all();
            if (m_peakThread.joinable())
            {
                m_peakThread.join();
            }
        }
        catch (...) // NOLINT(bugprone-empty-catch)
        {
            // Destructor must never propagate exceptions.
        }
    }

    void setPeakSamplingPeriod(std::chrono::milliseconds period) override
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_period = period;
        }
        m_cv.notify_all();
    }

  private:
    void peakLoop()
    {
        float                        phase = 0.0F;
        std::unique_lock<std::mutex> lock(m_mutex);
        while (!m_bStopping)
        {
            if (m_period.count() <= 0)
            {
                m_cv.wait(lock, [this]
                          { return m_bStopping || (m_period.count() > 0); });
                continue;
            }
            const auto waitPeriod = m_period;
            (void)m_cv.wait_for(lock, waitPeriod,
                                [this] { return m_bStopping; });
            if (m_bStopping || (m_period.count() <= 0))
            {
                continue;
            }

            phase += 0.25F;
            lock.unlock();
            m_pDev1->tickPeak(phase);
            m_pDev2->tickPeak(phase + 1.1F);
            m_pSess1->tickPeak(phase * 1.3F);
            m_pSess2->tickPeak((phase * 0.8F) + 0.7F);
            lock.lock();
        }
    }

    std::shared_ptr<MockAudioDevice>  m_pDev1;
    std::shared_ptr<MockAudioDevice>  m_pDev2;
    std::shared_ptr<MockAudioSession> m_pSess1;
    std::shared_ptr<MockAudioSession> m_pSess2;

    std::mutex                m_mutex;
    std::condition_variable   m_cv;
    bool                      m_bStopping = false;
    std::chrono::milliseconds m_period{0};
    std::thread               m_peakThread;
};

struct ScopedLogGuard
{
    ScopedLogGuard() = default;
    ~ScopedLogGuard()
    {
        try
        {
            vmx::setLogHandler(nullptr);
        }
        catch (...) // NOLINT(bugprone-empty-catch)
        {
            // Destructor must never propagate exceptions.
        }
    }

    ScopedLogGuard(const ScopedLogGuard &)            = delete;
    ScopedLogGuard &operator=(const ScopedLogGuard &) = delete;
};

} // namespace

/* ========================================================================== */
/* Forward Declarations                                                       */
/* ========================================================================== */

namespace
{

void handleSignal(int sig);
#ifdef _WIN32
BOOL WINAPI handleWindowsConsoleCtrl(DWORD ctrlType);
#endif
std::string currentTimestamp();
const char *logLevelToString(vmx::LogLevel level);
void        listSerialPorts();
std::shared_ptr<vso::server_transport::ITransport>
createAutoSerialTransport(uint32_t baudRate, std::mutex &logMutex, bool bQuiet);
int throwableMain(int argc, char *const *ppArgv);

} // namespace

/* ========================================================================== */
/* Public Function Implementations                                            */
/* ========================================================================== */

/**
 * @brief      Process entry point
 *
 * @param[in]  argc    The count of CLI arguments
 * @param      ppArgv  The CLI arguments array
 *
 * @return     EXIT_SUCCESS on successful process termination
 *             EXIT_FAILURE if process terminates with error
 */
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

void handleSignal(int /*sig*/)
{
    bStopRequested.store(true, std::memory_order_release);
}

#ifdef _WIN32
BOOL WINAPI handleWindowsConsoleCtrl(DWORD ctrlType)
{
    switch (ctrlType)
    {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
        case CTRL_LOGOFF_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            bStopRequested.store(true, std::memory_order_release);
            return TRUE;
        default: return FALSE;
    }
}
#endif

std::string currentTimestamp()
{
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms  = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm           tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &tt);
#else
    localtime_r(&tt, &tmBuf);
#endif
    char buf[32]{};
    (void)std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03d", tmBuf.tm_hour,
                        tmBuf.tm_min, tmBuf.tm_sec,
                        static_cast<int>(ms.count()));
    return buf;
}

const char *logLevelToString(vmx::LogLevel level)
{
    switch (level)
    {
        case vmx::LogLevel::Debug: return "DEBUG";
        case vmx::LogLevel::Info: return "INFO";
        case vmx::LogLevel::Warning: return "WARN";
        case vmx::LogLevel::Error: return "ERROR";
        default: return "LOG";
    }
}

void listSerialPorts()
{
    const auto ports = vso::server_transport::enumerateSerialPorts();
    const auto best  = vso::server_transport::findBestVsoSerialPort(ports);
    if (ports.empty())
    {
        fmt::print("No serial ports detected.\n");
        return;
    }
    for (const auto &port : ports)
    {
        const int  score   = vso::server_transport::scoreVsoSerialPort(port);
        const bool bIsBest = best.has_value() && (best->port == port.port);
        fmt::print("{}  score={:<3}{}\n",
                   vso::server_transport::formatSerialPortInfo(port), score,
                   bIsBest ? "  <-- auto-select" : "");
    }
}

std::shared_ptr<vso::server_transport::ITransport>
createAutoSerialTransport(uint32_t baudRate, std::mutex &logMutex, bool bQuiet)
{
    const auto pLastLoggedPort = std::make_shared<std::string>();
    const auto pWarnedWaiting  = std::make_shared<bool>(false);

    vso::server_transport::SerialConfig cfg;
    cfg.port           = "auto";
    cfg.baudRate       = baudRate;
    cfg.bAutoReconnect = true;
    cfg.portResolver   = [&logMutex, bQuiet, pLastLoggedPort,
                          pWarnedWaiting]() -> std::optional<std::string>
    {
        const auto detected = vso::server_transport::detectVsoSerialPort();
        if (!detected.has_value())
        {
            if (!bQuiet && !(*pWarnedWaiting))
            {
                *pWarnedWaiting = true;
                pLastLoggedPort->clear();
                const std::scoped_lock lock(logMutex);
                fmt::print(
                    stderr,
                    "[{}][server] Waiting for VSO USB-C / serial device...\n",
                    currentTimestamp());
                (void)std::fflush(stderr);
            }
            return std::nullopt;
        }
        *pWarnedWaiting = false;
        if (*pLastLoggedPort != detected->port)
        {
            *pLastLoggedPort = detected->port;
            if (!bQuiet)
            {
                const std::scoped_lock lock(logMutex);
                fmt::print(
                    stderr, "[{}][server] Auto-detected VSO device: {}\n",
                    currentTimestamp(),
                    vso::server_transport::formatSerialPortInfo(*detected));
                (void)std::fflush(stderr);
            }
        }
        return detected->port;
    };
    return std::make_shared<vso::server_transport::SerialTransport>(
        std::move(cfg));
}

int throwableMain(int argc, char *const *ppArgv)
{
    CLI::App    cli{"vmx serial observer host v1.0"};
    std::string bindAddr = "127.0.0.1";
    uint16_t    tcpPort  = 9000U;
    std::string serialPort;
    uint32_t    baudRate                 = 115200U;
    uint16_t    peakSamplingPeriodMillis = 125U;
    uint32_t    heartbeatTimeoutMillis   = 3000U;
    bool        bMockMixer               = false;
    bool        bListPorts               = false;
    bool        bVerbose                 = false;
    bool        bQuiet                   = false;

    auto *pTcpOpt = cli.add_option(
        "--tcp", tcpPort,
        "TCP port to listen on (0 for ephemeral port; e.g. --tcp 9000)");
    auto *pSerialOpt = cli.add_option(
        "-s,--serial", serialPort,
        "Serial device path (e.g. /dev/cu.usbmodem*, COM3) or 'auto' (default "
        "when neither --tcp nor --serial is given)");
    pTcpOpt->excludes(pSerialOpt);

    cli.add_option("--bind", bindAddr, "TCP bind address (default: 127.0.0.1)");
    cli.add_option("-b,--baud", baudRate, "Serial baud rate (default: 115200)");
    cli.add_option("-p,--peakSamplingPeriod", peakSamplingPeriodMillis,
                   "Default peak meter sampling period in ms; 0 disables "
                   "sampling");
    cli.add_option("--heartbeatTimeout", heartbeatTimeoutMillis,
                   "Client heartbeat timeout in ms; 0 disables timeout");
    cli.add_flag(
        "--mock-mixer", bMockMixer,
        "Use synthetic mock audio devices/sessions instead of OS mixer");
    cli.add_flag("--list-ports", bListPorts,
                 "List detected serial/USB-C ports and VSO auto-detect scores, "
                 "then exit");
    cli.add_flag("-v,--verbose", bVerbose, "Include vmx DEBUG logs");
    cli.add_flag("-q,--quiet", bQuiet,
                 "Suppress live server & vmx diagnostic logs");

    CLI11_PARSE(cli, argc, ppArgv);

    if (bListPorts)
    {
        listSerialPorts();
        return EXIT_SUCCESS;
    }

    const ScopedLogGuard logGuard;

    std::mutex logMutex;
    if (!bQuiet)
    {
        vmx::setLogHandler(
            [&logMutex, bVerbose](vmx::LogLevel      level,
                                  const std::string &component,
                                  const std::string &message)
            {
                if (!bVerbose && (level == vmx::LogLevel::Debug))
                {
                    return;
                }
                const std::scoped_lock lock(logMutex);
                fmt::print(stderr, "[{}][vmx:{}][{}] {}\n", currentTimestamp(),
                           logLevelToString(level), component, message);
                (void)std::fflush(stderr);
            });
    }

    // Build concrete transport: explicit --tcp, explicit --serial <port>, or
    // auto-detect VSO USB-C/Serial.
    std::shared_ptr<vso::server_transport::ITransport> pTransport;
    const bool bUseTcp = (pTcpOpt->count() > 0U);
    const bool bUseAutoSerial =
        (!bUseTcp) && (serialPort.empty() || (serialPort == "auto"));

    if (bUseTcp)
    {
        pTransport =
            std::make_shared<vso::server_transport::TcpServerTransport>(
                bindAddr, tcpPort);
    }
    else if (bUseAutoSerial)
    {
        pTransport = createAutoSerialTransport(baudRate, logMutex, bQuiet);
    }
    else
    {
        vso::server_transport::SerialConfig cfg;
        cfg.port           = serialPort;
        cfg.baudRate       = baudRate;
        cfg.bAutoReconnect = true;
        pTransport = std::make_shared<vso::server_transport::SerialTransport>(
            std::move(cfg));
    }

    // Initialize VMX mixer (OS backend or synthetic mock mixer), bridge, and
    // protocol session.
    const std::shared_ptr<vmx::VolumeMixer> pMixer =
        bMockMixer
            ? std::static_pointer_cast<vmx::VolumeMixer>(
                  std::make_shared<MockVolumeMixer>())
            : std::shared_ptr<vmx::VolumeMixer>(vmx::createVolumeMixer());
    const auto pBridge = std::make_shared<vso::server::VmxBridge>(pMixer);

    vso::server::ServerSessionConfig sessionCfg;
    sessionCfg.defaultPeakPeriod =
        std::chrono::milliseconds(peakSamplingPeriodMillis);
    sessionCfg.heartbeatTimeout =
        std::chrono::milliseconds(heartbeatTimeoutMillis);
    if (!bQuiet)
    {
        sessionCfg.logCallback = [&logMutex](const std::string &line)
        {
            const std::scoped_lock lock(logMutex);
            fmt::print(stderr, "[{}][server] {}\n", currentTimestamp(), line);
            (void)std::fflush(stderr);
        };
    }

    vso::server::ServerSession session(pTransport, pBridge,
                                       std::move(sessionCfg));

    bStopRequested.store(false, std::memory_order_release);
    (void)std::signal(SIGINT, handleSignal);
    (void)std::signal(SIGTERM, handleSignal);
#ifdef SIGHUP
    (void)std::signal(SIGHUP, handleSignal);
#endif
#ifdef _WIN32
    (void)::SetConsoleCtrlHandler(handleWindowsConsoleCtrl, TRUE);
#endif

    if (!session.start())
    {
        fmt::print(stderr, "Failed to start server transport on {}\n",
                   pTransport->endpointDescription());
        return EXIT_FAILURE;
    }

    // Emit machine-readable startup line (useful for scripts and --tcp 0 tests)
    fmt::print("LISTENING {}\n", pTransport->endpointDescription());
    (void)std::fflush(stdout);

    while (!bStopRequested.load(std::memory_order_acquire))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    session.stop();
#ifdef _WIN32
    (void)::SetConsoleCtrlHandler(handleWindowsConsoleCtrl, FALSE);
#endif
    return EXIT_SUCCESS;
}

} // namespace
