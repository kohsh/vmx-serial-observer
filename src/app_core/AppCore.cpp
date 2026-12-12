/**
 * @file AppCore.cpp
 * @ingroup vmxdeck_app_core
 * @brief The one object a native host app binds to.
 */

/* ==== Application Includes ================================================ */
#include <vmxdeck/app_core/AppCore.h>

/* ==== Library Includes ==================================================== */
#include <vmxdeck/host_service/ClientHost.h>
#include <vmxdeck/local_mixer/LocalMixerObserver.h>
#include <vmxdeck/mixer_host/MixerHost.h>
#include <vmxdeck/mixer_mock/MockVolumeMixer.h>
#include <vmxdeck/web_assets/WebAssets.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <exception>
#include <mutex>
#include <utility>

namespace vmxdeck::app_core
{

/* ==== Forward Declarations ================================================ */

namespace
{
vmxdeck::host_service::SerialSourceConfig
serialConfig(const AppSettings &settings);
vmxdeck::host_service::TcpSourceConfig tcpConfig(const AppSettings &settings);
vmxdeck::host_service::WebSourceConfig webConfig(const AppSettings &settings);
bool sameSerial(const AppSettings &a, const AppSettings &b);
bool sameTcp(const AppSettings &a, const AppSettings &b);
bool sameWeb(const AppSettings &a, const AppSettings &b);

/** @brief Why the last `AppCore::create()` failed. */
struct CreateError
{
    std::mutex  mutex;
    std::string message;
};
CreateError &createError();
void         storeError(
    std::mutex  &mutex,
    std::string &target,
    const char  *pMessage
) noexcept;
} // namespace

/* ==== Internal Types ====================================================== */

struct AppCore::Impl
{
    std::shared_ptr<vmxdeck::mixer_host::MixerHost> pMixerHost;
    vmxdeck::local_mixer::LocalMixerObserver        observer;
    vmxdeck::host_service::ClientHost               clientHost;

    mutable std::mutex mutex; /**< Guards the members below. */
    AppSettings        settings;
    std::string        lastError;
    bool               bRunning = false;

    std::mutex wakeMutex; /**< Guards the wake handler. */
    WakeFn     pWake        = nullptr;
    void      *pWakeContext = nullptr;

    explicit Impl(
        const std::shared_ptr<vmxdeck::mixer_host::MixerHost> &pHost
    )
    : pMixerHost(pHost), observer(pHost), clientHost(pHost, {})
    {
        observer.setWakeCallback([this] { wake(); });
        clientHost.setWakeCallback([this] { wake(); });
    }

    ~Impl()
    {
        clientHost.setWakeCallback(nullptr);
        observer.setWakeCallback(nullptr);
        clientHost.stop();
        observer.stop();
    }

    Impl(const Impl &)            = delete;
    Impl &operator=(const Impl &) = delete;
    Impl(Impl &&)                 = delete;
    Impl &operator=(Impl &&)      = delete;

    void wake()
    {
        const std::scoped_lock lock(wakeMutex);
        if (pWake != nullptr)
        {
            pWake(pWakeContext);
        }
    }

    /** @brief Records the network sources' errors, if they have any. */
    bool noteSourceResult(
        bool bOk
    )
    {
        if (!bOk)
        {
            const auto  snap = clientHost.snapshot();
            std::string error;
            for (const auto *pError : {&snap.tcp.error, &snap.web.error})
            {
                if (!pError->empty())
                {
                    error += (error.empty() ? "" : "; ") + *pError;
                }
            }
            const std::scoped_lock lock(mutex);
            lastError =
                error.empty() ? std::string("a client source failed") : error;
        }
        return bOk;
    }
};

/* ==== Public Function Implementations ===================================== */

AppCore::AppCore
(
    std::shared_ptr<Impl> pImpl
)
: m_pImpl(std::move(pImpl))
{
}

AppCore
AppCore::create
(
    bool bMockMixer
) noexcept
{
    try
    {
        const auto pHost =
            bMockMixer
                ? std::make_shared<vmxdeck::mixer_host::MixerHost>(
                      std::make_shared<vmxdeck::mixer_mock::MockVolumeMixer>()
                  )
                : vmxdeck::mixer_host::MixerHost::createSystem();
        return AppCore(std::make_shared<Impl>(pHost));
    }
    catch (const std::exception &e)
    {
        storeError(createError().mutex, createError().message, e.what());
    }
    catch (...)
    {
        storeError(
            createError().mutex, createError().message,
            "unknown error creating the mixer"
        );
    }
    return {};
}

std::string
AppCore::lastCreateError() noexcept
{
    try
    {
        const std::scoped_lock lock(createError().mutex);
        return createError().message;
    }
    catch (...)
    {
        return {};
    }
}

bool
AppCore::isValid() const noexcept
{
    return m_pImpl != nullptr;
}

bool
AppCore::start
(
    const AppSettings &settings
) noexcept
{
    if (!m_pImpl)
    {
        return false;
    }
    try
    {
        {
            const std::scoped_lock lock(m_pImpl->mutex);
            if (m_pImpl->bRunning)
            {
                return true;
            }
            m_pImpl->bRunning = true;
            m_pImpl->settings = settings;
            m_pImpl->lastError.clear();
        }
        m_pImpl->observer.start();
        m_pImpl->clientHost.setSerialSource(serialConfig(settings));
        (void)m_pImpl->clientHost.setTcpSource(tcpConfig(settings));
        (void)m_pImpl->clientHost.setWebSource(webConfig(settings));
        return m_pImpl->noteSourceResult(m_pImpl->clientHost.start());
    }
    catch (const std::exception &e)
    {
        storeError(m_pImpl->mutex, m_pImpl->lastError, e.what());
        return false;
    }
    catch (...)
    {
        return false;
    }
}

void
AppCore::stop() noexcept
{
    if (!m_pImpl)
    {
        return;
    }
    try
    {
        {
            const std::scoped_lock lock(m_pImpl->mutex);
            if (!m_pImpl->bRunning)
            {
                return;
            }
            m_pImpl->bRunning = false;
        }
        m_pImpl->clientHost.stop();
        m_pImpl->observer.stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Nothing may escape into the binding.
    }
}

bool
AppCore::isRunning() const noexcept
{
    if (!m_pImpl)
    {
        return false;
    }
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->bRunning;
}

bool
AppCore::applySettings
(
    const AppSettings &settings
) noexcept
{
    if (!m_pImpl)
    {
        return false;
    }
    try
    {
        AppSettings old;
        bool        bRunning = false;
        {
            const std::scoped_lock lock(m_pImpl->mutex);
            old               = m_pImpl->settings;
            m_pImpl->settings = settings;
            bRunning          = m_pImpl->bRunning;
            m_pImpl->lastError.clear();
        }
        if (!sameSerial(old, settings))
        {
            m_pImpl->clientHost.setSerialSource(serialConfig(settings));
        }
        bool bOk = true;
        if (!sameTcp(old, settings))
        {
            bOk = m_pImpl->clientHost.setTcpSource(tcpConfig(settings)) && bOk;
        }
        if (!sameWeb(old, settings))
        {
            bOk = m_pImpl->clientHost.setWebSource(webConfig(settings)) && bOk;
        }
        return !bRunning || m_pImpl->noteSourceResult(bOk);
    }
    catch (const std::exception &e)
    {
        storeError(m_pImpl->mutex, m_pImpl->lastError, e.what());
        return false;
    }
    catch (...)
    {
        return false;
    }
}

// Can only throw building a default AppSettings string when out of memory.
AppSettings
AppCore::settings() const noexcept // NOLINT(bugprone-exception-escape)
{
    if (!m_pImpl)
    {
        return {};
    }
    try
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        return m_pImpl->settings;
    }
    catch (...)
    {
        return {};
    }
}

std::string
AppCore::lastError() const noexcept
{
    if (!m_pImpl)
    {
        return lastCreateError();
    }
    try
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        return m_pImpl->lastError;
    }
    catch (...)
    {
        return {};
    }
}

void
AppCore::setWakeHandler
(
    WakeFn pFn,
    void  *pContext
) noexcept
{
    if (!m_pImpl)
    {
        return;
    }
    const std::scoped_lock lock(m_pImpl->wakeMutex);
    m_pImpl->pWake        = pFn;
    m_pImpl->pWakeContext = pContext;
}

vmxdeck::local_mixer::LocalMixerSnapshot
AppCore::mixerSnapshot() const noexcept
{
    try
    {
        return m_pImpl ? m_pImpl->observer.snapshot()
                       : vmxdeck::local_mixer::LocalMixerSnapshot{};
    }
    catch (...)
    {
        return {};
    }
}

std::vector<vmxdeck::local_mixer::LocalMixerEvent>
AppCore::takeMixerEvents() noexcept
{
    try
    {
        return m_pImpl ? m_pImpl->observer.takeEvents()
                       : std::vector<vmxdeck::local_mixer::LocalMixerEvent>{};
    }
    catch (...)
    {
        return {};
    }
}

std::vector<vmxdeck::local_mixer::LocalPeak>
AppCore::takePeaks() noexcept
{
    try
    {
        return m_pImpl ? m_pImpl->observer.takePeaks()
                       : std::vector<vmxdeck::local_mixer::LocalPeak>{};
    }
    catch (...)
    {
        return {};
    }
}

void
AppCore::setPeakPeriodMs
(
    uint32_t periodMs
) noexcept
{
    try
    {
        if (m_pImpl)
        {
            m_pImpl->observer.setPeakPeriod(
                std::chrono::milliseconds(periodMs)
            );
        }
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Nothing may escape into the binding.
    }
}

vmxdeck::local_mixer::LocalCommandStatus
AppCore::setDeviceVolume
(
    const std::string &deviceId,
    float              volume
) noexcept
{
    try
    {
        return m_pImpl
                   ? m_pImpl->observer.setDeviceVolume(deviceId, volume)
                   : vmxdeck::local_mixer::LocalCommandStatus::UnknownTarget;
    }
    catch (...)
    {
        return vmxdeck::local_mixer::LocalCommandStatus::BackendFailed;
    }
}

vmxdeck::local_mixer::LocalCommandStatus
AppCore::setDeviceMute
(
    const std::string &deviceId,
    bool               bMuted
) noexcept
{
    try
    {
        return m_pImpl
                   ? m_pImpl->observer.setDeviceMute(deviceId, bMuted)
                   : vmxdeck::local_mixer::LocalCommandStatus::UnknownTarget;
    }
    catch (...)
    {
        return vmxdeck::local_mixer::LocalCommandStatus::BackendFailed;
    }
}

vmxdeck::local_mixer::LocalCommandStatus
AppCore::setSessionVolume
(
    const std::string &deviceId,
    const std::string &sessionId,
    float              volume
) noexcept
{
    try
    {
        return m_pImpl
                   ? m_pImpl->observer.setSessionVolume(
                         deviceId, sessionId, volume
                     )
                   : vmxdeck::local_mixer::LocalCommandStatus::UnknownTarget;
    }
    catch (...)
    {
        return vmxdeck::local_mixer::LocalCommandStatus::BackendFailed;
    }
}

vmxdeck::local_mixer::LocalCommandStatus
AppCore::setSessionMute
(
    const std::string &deviceId,
    const std::string &sessionId,
    bool               bMuted
) noexcept
{
    try
    {
        return m_pImpl
                   ? m_pImpl->observer.setSessionMute(
                         deviceId, sessionId, bMuted
                     )
                   : vmxdeck::local_mixer::LocalCommandStatus::UnknownTarget;
    }
    catch (...)
    {
        return vmxdeck::local_mixer::LocalCommandStatus::BackendFailed;
    }
}

vmxdeck::host_service::ClientHostSnapshot
AppCore::clientSnapshot() const noexcept
{
    try
    {
        return m_pImpl ? m_pImpl->clientHost.snapshot()
                       : vmxdeck::host_service::ClientHostSnapshot{};
    }
    catch (...)
    {
        return {};
    }
}

std::vector<vmxdeck::host_service::ClientHostEvent>
AppCore::takeClientEvents() noexcept
{
    try
    {
        return m_pImpl ? m_pImpl->clientHost.takeEvents()
                       : std::vector<vmxdeck::host_service::ClientHostEvent>{};
    }
    catch (...)
    {
        return {};
    }
}

/* ==== Static Function Implementations ===================================== */

namespace
{

vmxdeck::host_service::SerialSourceConfig
serialConfig
(
    const AppSettings &settings
)
{
    vmxdeck::host_service::SerialSourceConfig cfg;
    cfg.bEnabled = settings.bSerialEnabled;
    cfg.port     = settings.serialPort;
    cfg.baudRate = settings.serialBaudRate;
    return cfg;
}

vmxdeck::host_service::TcpSourceConfig
tcpConfig
(
    const AppSettings &settings
)
{
    return {
        .bEnabled       = settings.bTcpEnabled,
        .bindHost       = settings.tcpBindHost,
        .port           = settings.tcpPort,
        .maxConnections = settings.maxTcpClients,
    };
}

vmxdeck::host_service::WebSourceConfig
webConfig
(
    const AppSettings &settings
)
{
    return {
        .bEnabled       = settings.bWebEnabled,
        .bindHost       = settings.webBindHost,
        .port           = settings.webPort,
        .maxConnections = settings.maxTcpClients,
        .assets         = vmxdeck::web_assets::findWebAsset,
    };
}

bool
sameSerial
(
    const AppSettings &a,
    const AppSettings &b
)
{
    return (a.bSerialEnabled == b.bSerialEnabled) &&
           (a.serialPort == b.serialPort) &&
           (a.serialBaudRate == b.serialBaudRate);
}

bool
sameTcp
(
    const AppSettings &a,
    const AppSettings &b
)
{
    return (a.bTcpEnabled == b.bTcpEnabled) &&
           (a.tcpBindHost == b.tcpBindHost) && (a.tcpPort == b.tcpPort) &&
           (a.maxTcpClients == b.maxTcpClients);
}

bool
sameWeb
(
    const AppSettings &a,
    const AppSettings &b
)
{
    return (a.bWebEnabled == b.bWebEnabled) &&
           (a.webBindHost == b.webBindHost) && (a.webPort == b.webPort) &&
           (a.maxTcpClients == b.maxTcpClients);
}

CreateError &
createError()
{
    static CreateError error;
    return error;
}

void
storeError
(
    std::mutex  &mutex,
    std::string &target,
    const char  *pMessage
) noexcept
{
    try
    {
        const std::scoped_lock lock(mutex);
        target = pMessage;
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Out of memory: keep the previous message.
    }
}

} // namespace

} // namespace vmxdeck::app_core
