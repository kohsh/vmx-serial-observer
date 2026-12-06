/**
 * @file server/main.cpp
 * @ingroup vso_server
 * @brief Host daemon CLI entry point wiring `vso::server::VmxBridge` and
 *        `vso::server::ServerSession` to `vso::server_transport::TcpServerTransport` or
 *        `vso::server_transport::SerialTransport` (plus `--mock-mixer`).
 */
/* ==== Application Includes =============================================== */
#include <vso/server/ServerSession.h>
#include <vso/server/VmxBridge.h>
#include <vso/server_transport/SerialDiscovery.h>
#include <vso/server_transport/SerialTransport.h>
#include <vso/server_transport/TcpServerTransport.h>

/* ==== Standard Library Includes ========================================== */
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
#include <string>
#include <thread>

/* ==== Open Source Includes =============================================== */
#include <CLI/CLI.hpp>
#include <fmt/core.h>
#include <vmx/VolumeMixer.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace
{

std::atomic<bool> g_stopRequested{false};

void
handleSignal(int /*sig*/)
{
    g_stopRequested.store(true, std::memory_order_release);
}

#if defined(_WIN32)
BOOL WINAPI
handleWindowsConsoleCtrl(DWORD ctrlType)
{
    switch (ctrlType)
    {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        g_stopRequested.store(true, std::memory_order_release);
        return TRUE;
    default:
        return FALSE;
    }
}
#endif

std::string
currentTimestamp()
{
    using namespace std::chrono;
    const auto now   = system_clock::now();
    const auto ms    = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &tt);
#else
    localtime_r(&tt, &tmBuf);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03d",
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec, static_cast<int>(ms.count()));
    return buf;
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

/* ==== Built-in Synthetic Mixer (--mock-mixer) ============================ */

class MockAudioSession final : public vmx::AudioSession
{
public:
    MockAudioSession(std::string name, uint32_t pid, float vol, bool muted)
    {
        updateName(std::move(name));
        updateProcessId(pid);
        updateState(State::Active);
        updateVolume(vol);
        updateMute(muted);
        updateControlCapability(ControlCapability::Full);
    }

    bool changeVolume(float volume) override
    {
        updateVolume(std::clamp(volume, 0.0f, 1.0f));
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        updateMute(bMuted);
        return true;
    }

    void tickPeak(float phase)
    {
        const float level = isMuted() ? 0.0f : (0.5f + 0.45f * std::sin(phase)) * getVolume();
        updatePeakSample(std::clamp(level, 0.0f, 1.0f));
    }
};

class MockAudioDevice final : public vmx::AudioDevice
{
public:
    MockAudioDevice(std::string name, bool isDefault, float vol, bool muted)
    {
        updateName(std::move(name));
        updateState(State::Active);
        updateDefault(isDefault);
        updateVolume(vol);
        updateMute(muted);
    }

    bool changeVolume(float volume) override
    {
        updateVolume(std::clamp(volume, 0.0f, 1.0f));
        return true;
    }

    bool changeMute(bool bMuted) override
    {
        updateMute(bMuted);
        return true;
    }

    void addMockSession(const std::string &id, std::shared_ptr<MockAudioSession> sess)
    {
        addSession(id, std::move(sess));
    }

    void tickPeak(float phase)
    {
        const float level = isMuted() ? 0.0f : (0.4f + 0.5f * std::sin(phase)) * getVolume();
        updatePeakSample(std::clamp(level, 0.0f, 1.0f));
    }
};

class MockVolumeMixer final : public vmx::VolumeMixer
{
public:
    MockVolumeMixer()
    {
        m_dev1  = std::make_shared<MockAudioDevice>("Mock Speakers", true, 0.75f, false);
        m_dev2  = std::make_shared<MockAudioDevice>("Mock Headphones", false, 0.50f, false);
        m_sess1 = std::make_shared<MockAudioSession>("Mock Music", 1001u, 0.80f, false);
        m_sess2 = std::make_shared<MockAudioSession>("Mock Browser", 2002u, 0.60f, false);

        m_dev1->addMockSession("mock-music", m_sess1);
        m_dev1->addMockSession("mock-browser", m_sess2);
        addDevice("mock-speakers", m_dev1);
        addDevice("mock-headphones", m_dev2);

        m_peakThread = std::thread([this]() { peakLoop(); });
    }

    ~MockVolumeMixer() override
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopping = true;
        }
        m_cv.notify_all();
        if (m_peakThread.joinable())
        {
            m_peakThread.join();
        }
    }

    void setPeakSamplingPeriod(std::chrono::milliseconds period) override
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_period = period;
        }
        m_cv.notify_all();
    }

private:
    void peakLoop()
    {
        float phase = 0.0f;
        std::unique_lock<std::mutex> lock(m_mutex);
        while (!m_stopping)
        {
            if (m_period.count() <= 0)
            {
                m_cv.wait(lock, [this]() { return m_stopping || (m_period.count() > 0); });
                continue;
            }
            const auto waitPeriod = m_period;
            m_cv.wait_for(lock, waitPeriod, [this]() { return m_stopping; });
            if (m_stopping || (m_period.count() <= 0))
            {
                continue;
            }

            phase += 0.25f;
            lock.unlock();
            m_dev1->tickPeak(phase);
            m_dev2->tickPeak(phase + 1.1f);
            m_sess1->tickPeak(phase * 1.3f);
            m_sess2->tickPeak(phase * 0.8f + 0.7f);
            lock.lock();
        }
    }

    std::shared_ptr<MockAudioDevice>  m_dev1;
    std::shared_ptr<MockAudioDevice>  m_dev2;
    std::shared_ptr<MockAudioSession> m_sess1;
    std::shared_ptr<MockAudioSession> m_sess2;

    std::mutex                m_mutex;
    std::condition_variable   m_cv;
    bool                      m_stopping = false;
    std::chrono::milliseconds m_period{0};
    std::thread               m_peakThread;
};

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
    bool         mockMixer                = false;
    bool         listPorts                = false;
    bool         verbose                  = false;
    bool         quiet                    = false;

    auto *tcpOpt    = cli.add_option("--tcp", tcpPort, "TCP port to listen on (0 for ephemeral port; e.g. --tcp 9000)");
    auto *serialOpt = cli.add_option("-s,--serial", serialPort, "Serial device path (e.g. /dev/cu.usbmodem*, COM3) or 'auto' (default when neither --tcp nor --serial is given)");
    tcpOpt->excludes(serialOpt);

    cli.add_option("--bind", bindAddr, "TCP bind address (default: 127.0.0.1)");
    cli.add_option("-b,--baud", baudRate, "Serial baud rate (default: 115200)");
    cli.add_option("-p,--peakSamplingPeriod", peakSamplingPeriodMillis, "Default peak meter sampling period in ms; 0 disables sampling");
    cli.add_option("--heartbeatTimeout", heartbeatTimeoutMillis, "Client heartbeat timeout in ms; 0 disables timeout");
    cli.add_flag("--mock-mixer", mockMixer, "Use synthetic mock audio devices/sessions instead of OS mixer");
    cli.add_flag("--list-ports", listPorts, "List detected serial/USB-C ports and VSO auto-detect scores, then exit");
    cli.add_flag("-v,--verbose", verbose, "Include vmx DEBUG logs");
    cli.add_flag("-q,--quiet", quiet, "Suppress live server & vmx diagnostic logs");

    CLI11_PARSE(cli, argc, argv);

    if (listPorts)
    {
        const auto ports = vso::server_transport::enumerateSerialPorts();
        const auto best  = vso::server_transport::findBestVsoSerialPort(ports);
        if (ports.empty())
        {
            fmt::print("No serial ports detected.\n");
            return EXIT_SUCCESS;
        }
        for (const auto &p : ports)
        {
            const int  score   = vso::server_transport::scoreVsoSerialPort(p);
            const bool isBest  = best.has_value() && (best->port == p.port);
            fmt::print("{}  score={:<3}{}\n",
                       vso::server_transport::formatSerialPortInfo(p),
                       score,
                       isBest ? "  <-- auto-select" : "");
        }
        return EXIT_SUCCESS;
    }

    struct ScopedLogGuard
    {
        ~ScopedLogGuard() { vmx::setLogHandler(nullptr); }
    } logGuard;

    std::mutex logMutex;
    if (!quiet)
    {
        vmx::setLogHandler(
            [&logMutex, verbose](vmx::LogLevel level, const std::string &component, const std::string &message)
            {
                if (!verbose && (level == vmx::LogLevel::Debug))
                {
                    return;
                }
                std::lock_guard<std::mutex> lock(logMutex);
                fmt::print(stderr, "[{}][vmx:{}][{}] {}\n",
                           currentTimestamp(), logLevelToString(level), component, message);
                std::fflush(stderr);
            });
    }

    // Build concrete transport: explicit --tcp, explicit --serial <port>, or auto-detect VSO USB-C/Serial
    std::shared_ptr<vso::server_transport::ITransport> transport;
    const bool useTcp        = (tcpOpt->count() > 0u);
    const bool useAutoSerial = (!useTcp) && (serialPort.empty() || serialPort == "auto");

    if (useTcp)
    {
        transport = std::make_shared<vso::server_transport::TcpServerTransport>(bindAddr, tcpPort);
    }
    else if (useAutoSerial)
    {
        auto lastLoggedPort = std::make_shared<std::string>();
        auto warnedWaiting  = std::make_shared<bool>(false);

        vso::server_transport::SerialConfig cfg;
        cfg.port          = "auto";
        cfg.baudRate      = baudRate;
        cfg.autoReconnect = true;
        cfg.portResolver  = [&logMutex, quiet, lastLoggedPort, warnedWaiting]() -> std::optional<std::string>
        {
            const auto detected = vso::server_transport::detectVsoSerialPort();
            if (!detected.has_value())
            {
                if (!quiet && !(*warnedWaiting))
                {
                    *warnedWaiting = true;
                    lastLoggedPort->clear();
                    std::lock_guard<std::mutex> lock(logMutex);
                    fmt::print(stderr, "[{}][server] Waiting for VSO USB-C / serial device...\n", currentTimestamp());
                    std::fflush(stderr);
                }
                return std::nullopt;
            }
            *warnedWaiting = false;
            if (*lastLoggedPort != detected->port)
            {
                *lastLoggedPort = detected->port;
                if (!quiet)
                {
                    std::lock_guard<std::mutex> lock(logMutex);
                    fmt::print(stderr, "[{}][server] Auto-detected VSO device: {}\n",
                               currentTimestamp(), vso::server_transport::formatSerialPortInfo(*detected));
                    std::fflush(stderr);
                }
            }
            return detected->port;
        };
        transport = std::make_shared<vso::server_transport::SerialTransport>(std::move(cfg));
    }
    else
    {
        vso::server_transport::SerialConfig cfg;
        cfg.port          = serialPort;
        cfg.baudRate      = baudRate;
        cfg.autoReconnect = true;
        transport         = std::make_shared<vso::server_transport::SerialTransport>(std::move(cfg));
    }

    // Initialize VMX mixer (OS backend or synthetic mock mixer), bridge, and protocol session
    std::shared_ptr<vmx::VolumeMixer> mixer = mockMixer
                                                  ? std::static_pointer_cast<vmx::VolumeMixer>(std::make_shared<MockVolumeMixer>())
                                                  : std::shared_ptr<vmx::VolumeMixer>(vmx::createVolumeMixer());
    auto bridge = std::make_shared<vso::server::VmxBridge>(mixer);

    vso::server::ServerSessionConfig sessionCfg;
    sessionCfg.defaultPeakPeriod = std::chrono::milliseconds(peakSamplingPeriodMillis);
    sessionCfg.heartbeatTimeout  = std::chrono::milliseconds(heartbeatTimeoutMillis);
    if (!quiet)
    {
        sessionCfg.logCallback = [&logMutex](const std::string &line)
        {
            std::lock_guard<std::mutex> lock(logMutex);
            fmt::print(stderr, "[{}][server] {}\n", currentTimestamp(), line);
            std::fflush(stderr);
        };
    }

    vso::server::ServerSession session(transport, bridge, std::move(sessionCfg));

    g_stopRequested.store(false, std::memory_order_release);
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);
#if defined(SIGHUP)
    std::signal(SIGHUP, handleSignal);
#endif
#if defined(_WIN32)
    (void)::SetConsoleCtrlHandler(handleWindowsConsoleCtrl, TRUE);
#endif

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
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    session.stop();
#if defined(_WIN32)
    (void)::SetConsoleCtrlHandler(handleWindowsConsoleCtrl, FALSE);
#endif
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
