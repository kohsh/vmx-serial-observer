/**
 * @file VmxDeckTypes.h
 * @brief The .NET types `VmxDeck::Bridge::VmxDeckCore` hands out: managed copies of
 *        AppCore's mixer, client and settings types.
 *
 * Plain data with settable properties; the C# side (VmxDeckKit) turns them into
 * its own immutable records. The enums keep the native enums' order.
 */
#pragma once

namespace VmxDeck::Bridge
{

/* ==== Mixer =============================================================== */

/** @brief `vmxdeck::local_mixer::LocalDeviceState`. */
public enum class DeviceState
{
    Active,
    Disabled,
    NotPresent,
    Unplugged,
    Unknown,
};

/** @brief `vmxdeck::local_mixer::LocalSessionState`. */
public enum class SessionState
{
    Active,
    Inactive,
    Expired,
    Unknown,
};

/** @brief `vmxdeck::local_mixer::LocalControlCapability`. */
public enum class ControlCapability
{
    Full,
    PendingAuthorization,
    Unsupported,
};

/** @brief `vmxdeck::local_mixer::LocalCommandStatus`. */
public enum class CommandStatus
{
    Ok,
    UnknownTarget,
    NotControllable,
    InvalidValue,
    BackendFailed,
};

/** @brief `vmxdeck::local_mixer::LocalPeakTarget`. */
public enum class PeakTarget
{
    Device,
    Session,
};

/** @brief `vmxdeck::local_mixer::LocalDevice`. */
public ref class Device sealed
{
  public:
    property System::String ^Id;
    property System::String ^Name;
    property System::String ^IconPath;
    property DeviceState State;
    property bool        IsDefault;
    property float       Volume; /**< 0.0 to 1.0. */
    property bool        IsMuted;
};

/** @brief `vmxdeck::local_mixer::LocalSession`. */
public ref class Session sealed
{
  public:
    property System::String ^DeviceId;
    property System::String ^Id;
    property unsigned int     ProcessId;
    property System::String ^Name;
    property System::String ^IconPath;
    property SessionState      State;
    property ControlCapability Capability;
    property bool              IsSystemSounds;
    property float             Volume; /**< 0.0 to 1.0. */
    property bool              IsMuted;
};

/** @brief `vmxdeck::local_mixer::LocalPeak`. */
public ref class Peak sealed
{
  public:
    property PeakTarget      Target;
    property System::String ^DeviceId;
    property System::String ^SessionId; /**< Empty for a device peak. */
    property float           Level;     /**< 0.0 to 1.0. */
};

/** @brief `vmxdeck::local_mixer::LocalMixerSnapshot`. */
public ref class MixerSnapshot sealed
{
  public:
    property System::Collections::Generic::List<Device ^> ^Devices;
    property System::Collections::Generic::List<Session ^> ^Sessions;
};

/* ==== Clients ============================================================= */

/** @brief `vmxdeck::host_service::SerialSourceState`. */
public enum class SerialSourceState
{
    Off,
    WaitingForDevice,
    Serving,
};

/** @brief `vmxdeck::host_service::TcpSourceState`, for TCP and the web mixer. */
public enum class NetworkSourceState
{
    Off,
    Listening,
    Error,
};

/** @brief `vmxdeck::host_service::ClientKind`. */
public enum class ClientKind
{
    Serial,
    Tcp,
    Web,
};

/** @brief `vmxdeck::host_service::ClientState`. */
public enum class ClientState
{
    WaitingForLink,
    LinkUp,
    Connected,
};

/** @brief `vmxdeck::host_service::SerialSourceStatus`. */
public ref class SerialSourceStatus sealed
{
  public:
    property SerialSourceState State;
    property System::String ^Endpoint;
};

/** @brief `vmxdeck::host_service::TcpSourceStatus` (TCP or the web mixer). */
public ref class NetworkSourceStatus sealed
{
  public:
    property NetworkSourceState State;
    property System::String ^Endpoint; /**< `tcp://` or `http://`. */
    property System::String ^Error;
};

/** @brief `vmxdeck::host_service::ClientStatus`, with its session counters. */
public ref class ClientStatus sealed
{
  public:
    property unsigned long long Id;
    property ClientKind         Kind;
    property ClientState        State;
    property System::String ^Endpoint;
    property System::String ^DeviceDescription;
    property unsigned int     Epoch;
    property System::String ^LastReason;
    property unsigned int     FramesRx;
    property unsigned int     FramesTx;
    property unsigned int     CommandsHandled;
};

/** @brief `vmxdeck::host_service::ClientHostSnapshot`. */
public ref class ClientSnapshot sealed
{
  public:
    property SerialSourceStatus ^Serial;
    property NetworkSourceStatus ^Tcp;
    property NetworkSourceStatus ^Web;
    property System::Collections::Generic::List<ClientStatus ^> ^Clients;
};

/* ==== Settings ============================================================ */

/** @brief `vmxdeck::app_core::AppSettings`; a new one holds its defaults. */
public ref class Settings sealed
{
  public:
    Settings();

    property bool            SerialEnabled;
    property System::String ^SerialPort; /**< Empty auto-detects. */
    property unsigned int     SerialBaudRate;
    property bool             TcpEnabled;
    property System::String ^TcpBindHost;
    property unsigned short   TcpPort;
    property unsigned int     MaxTcpClients; /**< Also the web mixer's cap. */
    property bool             WebEnabled;
    property System::String ^WebBindHost;
    property unsigned short   WebPort;
};

} // namespace VmxDeck::Bridge
