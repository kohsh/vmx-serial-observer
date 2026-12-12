/**
 * @file VmxDeckCore.cpp
 * @brief `VmxDeck::Bridge::VmxDeckCore`: `vmxdeck::app_core::AppCore` for .NET.
 */

/* ==== Application Includes ================================================ */
#include "VmxDeckCore.h"

#include "Utf8.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

using System::Collections::Generic::List;
using System::Runtime::InteropServices::GCHandle;
using System::Runtime::InteropServices::GCHandleType;

namespace VmxDeck::Bridge
{

/* ==== Forward Declarations ================================================ */

namespace
{
void wakeThunk(void *pContext);
vmxdeck::app_core::AppSettings toNative(Settings ^settings);
Settings ^toManaged(const vmxdeck::app_core::AppSettings &settings);
Device ^toManaged(const vmxdeck::local_mixer::LocalDevice &device);
Session ^toManaged(const vmxdeck::local_mixer::LocalSession &session);
SerialSourceStatus ^toManaged(
    const vmxdeck::host_service::SerialSourceStatus &status
);
NetworkSourceStatus ^toManaged(const vmxdeck::host_service::TcpSourceStatus &status);
ClientStatus ^toManaged(const vmxdeck::host_service::ClientStatus &client);
} // namespace

/* ==== Public Function Implementations ===================================== */

Settings::Settings()
{
    const vmxdeck::app_core::AppSettings defaults;
    SerialEnabled  = defaults.bSerialEnabled;
    SerialPort     = VmxDeck::Bridge::toManaged(defaults.serialPort);
    SerialBaudRate = defaults.serialBaudRate;
    TcpEnabled     = defaults.bTcpEnabled;
    TcpBindHost    = VmxDeck::Bridge::toManaged(defaults.tcpBindHost);
    TcpPort        = defaults.tcpPort;
    MaxTcpClients  = defaults.maxTcpClients;
    WebEnabled     = defaults.bWebEnabled;
    WebBindHost    = VmxDeck::Bridge::toManaged(defaults.webBindHost);
    WebPort        = defaults.webPort;
}

VmxDeckCore ^VmxDeckCore::Create(bool mockMixer)
{
    auto core = vmxdeck::app_core::AppCore::create(mockMixer);
    if (!core.isValid())
    {
        return nullptr;
    }
    return gcnew VmxDeckCore(new vmxdeck::app_core::AppCore(std::move(core)));
}

System::String ^VmxDeckCore::LastCreateError::get()
{
    return VmxDeck::Bridge::toManaged(vmxdeck::app_core::AppCore::lastCreateError());
}

VmxDeckCore::VmxDeckCore(vmxdeck::app_core::AppCore *pCore)
    : m_pCore(pCore)
{
    m_self = GCHandle::ToIntPtr(GCHandle::Alloc(this, GCHandleType::Weak));
    m_pCore->setWakeHandler(&wakeThunk, m_self.ToPointer());
}

VmxDeckCore::~VmxDeckCore()
{
    this->!VmxDeckCore();
}

VmxDeckCore::!VmxDeckCore()
{
    if (m_pCore != nullptr)
    {
        // After this returns no wake can run, so the handle may go.
        m_pCore->setWakeHandler(nullptr, nullptr);
        m_pCore->stop();
        delete m_pCore;
        m_pCore = nullptr;
    }
    if (m_self != System::IntPtr::Zero)
    {
        GCHandle::FromIntPtr(m_self).Free();
        m_self = System::IntPtr::Zero;
    }
}

bool
VmxDeckCore::Start(Settings ^settings)
{
    return (m_pCore != nullptr) && m_pCore->start(toNative(settings));
}

void
VmxDeckCore::Stop()
{
    if (m_pCore != nullptr)
    {
        m_pCore->stop();
    }
}

bool
VmxDeckCore::ApplySettings(Settings ^settings)
{
    return (m_pCore != nullptr) && m_pCore->applySettings(toNative(settings));
}

bool
VmxDeckCore::IsRunning::get()
{
    return (m_pCore != nullptr) && m_pCore->isRunning();
}

Settings ^VmxDeckCore::CurrentSettings::get()
{
    return (m_pCore != nullptr) ? toManaged(m_pCore->settings())
                                : gcnew Settings();
}

System::String ^VmxDeckCore::LastError::get()
{
    return (m_pCore != nullptr) ? VmxDeck::Bridge::toManaged(m_pCore->lastError())
                                : System::String::Empty;
}

MixerSnapshot ^VmxDeckCore::GetMixerSnapshot()
{
    auto snapshot      = gcnew MixerSnapshot();
    snapshot->Devices  = gcnew List<Device ^>();
    snapshot->Sessions = gcnew List<Session ^>();
    if (m_pCore == nullptr)
    {
        return snapshot;
    }
    const auto native = m_pCore->mixerSnapshot();
    for (const auto &device : native.devices)
    {
        snapshot->Devices->Add(toManaged(device));
    }
    for (const auto &session : native.sessions)
    {
        snapshot->Sessions->Add(toManaged(session));
    }
    return snapshot;
}

bool
VmxDeckCore::TakeMixerChanges()
{
    return (m_pCore != nullptr) && !m_pCore->takeMixerEvents().empty();
}

List<Peak ^> ^VmxDeckCore::TakePeaks()
{
    auto peaks = gcnew List<Peak ^>();
    if (m_pCore == nullptr)
    {
        return peaks;
    }
    for (const auto &native : m_pCore->takePeaks())
    {
        auto peak = gcnew Peak();
        peak->Target =
            (native.target == vmxdeck::local_mixer::LocalPeakTarget::Device)
                ? PeakTarget::Device
                : PeakTarget::Session;
        peak->DeviceId  = VmxDeck::Bridge::toManaged(native.deviceId);
        peak->SessionId = VmxDeck::Bridge::toManaged(native.sessionId);
        peak->Level     = native.level;
        peaks->Add(peak);
    }
    return peaks;
}

void
VmxDeckCore::SetPeakPeriodMs(unsigned int periodMs)
{
    if (m_pCore != nullptr)
    {
        m_pCore->setPeakPeriodMs(periodMs);
    }
}

CommandStatus
VmxDeckCore::SetDeviceVolume(
    System::String ^deviceId,
    float           volume
)
{
    if (m_pCore == nullptr)
    {
        return CommandStatus::BackendFailed;
    }
    return static_cast<CommandStatus>(
        m_pCore->setDeviceVolume(VmxDeck::Bridge::toNative(deviceId), volume)
    );
}

CommandStatus
VmxDeckCore::SetDeviceMute(
    System::String ^deviceId,
    bool            muted
)
{
    if (m_pCore == nullptr)
    {
        return CommandStatus::BackendFailed;
    }
    return static_cast<CommandStatus>(
        m_pCore->setDeviceMute(VmxDeck::Bridge::toNative(deviceId), muted)
    );
}

CommandStatus
VmxDeckCore::SetSessionVolume(
    System::String ^deviceId,
    System::String ^sessionId,
    float           volume
)
{
    if (m_pCore == nullptr)
    {
        return CommandStatus::BackendFailed;
    }
    return static_cast<CommandStatus>(m_pCore->setSessionVolume(
        VmxDeck::Bridge::toNative(deviceId),
        VmxDeck::Bridge::toNative(sessionId),
        volume
    ));
}

CommandStatus
VmxDeckCore::SetSessionMute(
    System::String ^deviceId,
    System::String ^sessionId,
    bool            muted
)
{
    if (m_pCore == nullptr)
    {
        return CommandStatus::BackendFailed;
    }
    return static_cast<CommandStatus>(m_pCore->setSessionMute(
        VmxDeck::Bridge::toNative(deviceId),
        VmxDeck::Bridge::toNative(sessionId),
        muted
    ));
}

ClientSnapshot ^VmxDeckCore::GetClientSnapshot()
{
    auto snapshot     = gcnew ClientSnapshot();
    snapshot->Clients = gcnew List<ClientStatus ^>();
    const auto native =
        (m_pCore != nullptr) ? m_pCore->clientSnapshot()
                             : vmxdeck::host_service::ClientHostSnapshot{};
    snapshot->Serial = toManaged(native.serial);
    snapshot->Tcp    = toManaged(native.tcp);
    snapshot->Web    = toManaged(native.web);
    for (const auto &client : native.clients)
    {
        snapshot->Clients->Add(toManaged(client));
    }
    return snapshot;
}

bool
VmxDeckCore::TakeClientChanges()
{
    return (m_pCore != nullptr) && !m_pCore->takeClientEvents().empty();
}

void
VmxDeckCore::RaiseWake()
{
    Wake(this, System::EventArgs::Empty);
}

/* ==== Static Function Implementations ===================================== */

namespace
{

/** @brief AppCore's wake handler: raises `Wake` on the core, if it is
 *         still alive (the handle is weak). */
void
wakeThunk(void *pContext)
{
    auto handle = GCHandle::FromIntPtr(System::IntPtr(pContext));
    auto core   = dynamic_cast<VmxDeckCore ^>(handle.Target);
    if (core != nullptr)
    {
        core->RaiseWake();
    }
}

vmxdeck::app_core::AppSettings
toNative(Settings ^settings)
{
    vmxdeck::app_core::AppSettings native;
    if (settings == nullptr)
    {
        return native;
    }
    native.bSerialEnabled = settings->SerialEnabled;
    native.serialPort     = VmxDeck::Bridge::toNative(settings->SerialPort);
    native.serialBaudRate = settings->SerialBaudRate;
    native.bTcpEnabled    = settings->TcpEnabled;
    native.tcpBindHost    = VmxDeck::Bridge::toNative(settings->TcpBindHost);
    native.tcpPort        = settings->TcpPort;
    native.maxTcpClients  = settings->MaxTcpClients;
    native.bWebEnabled    = settings->WebEnabled;
    native.webBindHost    = VmxDeck::Bridge::toNative(settings->WebBindHost);
    native.webPort        = settings->WebPort;
    return native;
}

Settings ^toManaged(const vmxdeck::app_core::AppSettings &settings)
{
    auto managed            = gcnew Settings();
    managed->SerialEnabled  = settings.bSerialEnabled;
    managed->SerialPort     = VmxDeck::Bridge::toManaged(settings.serialPort);
    managed->SerialBaudRate = settings.serialBaudRate;
    managed->TcpEnabled     = settings.bTcpEnabled;
    managed->TcpBindHost    = VmxDeck::Bridge::toManaged(settings.tcpBindHost);
    managed->TcpPort        = settings.tcpPort;
    managed->MaxTcpClients  = settings.maxTcpClients;
    managed->WebEnabled     = settings.bWebEnabled;
    managed->WebBindHost    = VmxDeck::Bridge::toManaged(settings.webBindHost);
    managed->WebPort        = settings.webPort;
    return managed;
}

Device ^toManaged(const vmxdeck::local_mixer::LocalDevice &device)
{
    auto managed       = gcnew Device();
    managed->Id        = VmxDeck::Bridge::toManaged(device.id);
    managed->Name      = VmxDeck::Bridge::toManaged(device.name);
    managed->IconPath  = VmxDeck::Bridge::toManaged(device.iconPath);
    managed->State     = static_cast<DeviceState>(device.state);
    managed->IsDefault = device.bIsDefault;
    managed->Volume    = device.volume;
    managed->IsMuted   = device.bIsMuted;
    return managed;
}

Session ^toManaged(const vmxdeck::local_mixer::LocalSession &session)
{
    auto managed       = gcnew Session();
    managed->DeviceId  = VmxDeck::Bridge::toManaged(session.deviceId);
    managed->Id        = VmxDeck::Bridge::toManaged(session.id);
    managed->ProcessId = session.processId;
    managed->Name      = VmxDeck::Bridge::toManaged(session.name);
    managed->IconPath  = VmxDeck::Bridge::toManaged(session.iconPath);
    managed->State     = static_cast<SessionState>(session.state);
    managed->Capability     =
        static_cast<ControlCapability>(session.controlCapability);
    managed->IsSystemSounds = session.bIsSystemSounds;
    managed->Volume         = session.volume;
    managed->IsMuted        = session.bIsMuted;
    return managed;
}

SerialSourceStatus ^toManaged(
    const vmxdeck::host_service::SerialSourceStatus &status
)
{
    auto managed      = gcnew SerialSourceStatus();
    managed->State    = static_cast<SerialSourceState>(status.state);
    managed->Endpoint = VmxDeck::Bridge::toManaged(status.endpoint);
    return managed;
}

NetworkSourceStatus ^toManaged(const vmxdeck::host_service::TcpSourceStatus &status)
{
    auto managed      = gcnew NetworkSourceStatus();
    managed->State    = static_cast<NetworkSourceState>(status.state);
    managed->Endpoint = VmxDeck::Bridge::toManaged(status.endpoint);
    managed->Error    = VmxDeck::Bridge::toManaged(status.error);
    return managed;
}

ClientStatus ^toManaged(const vmxdeck::host_service::ClientStatus &client)
{
    auto managed      = gcnew ClientStatus();
    managed->Id       = client.id;
    managed->Kind     = static_cast<ClientKind>(client.kind);
    managed->State    = static_cast<ClientState>(client.state);
    managed->Endpoint = VmxDeck::Bridge::toManaged(client.endpoint);
    managed->DeviceDescription =
        VmxDeck::Bridge::toManaged(client.deviceDescription);
    managed->Epoch           = client.epoch;
    managed->LastReason      = VmxDeck::Bridge::toManaged(client.lastReason);
    managed->FramesRx        = client.stats.framesRx;
    managed->FramesTx        = client.stats.framesTx;
    managed->CommandsHandled = client.stats.commandsHandled;
    return managed;
}

} // namespace

} // namespace VmxDeck::Bridge
