// Value types for the mixer model, converted from the bridge's types.

using VmxDeck.Bridge;

namespace VmxDeck.Kit;

/// <summary>An output device.</summary>
public sealed record MixerDevice(
    string Id,
    string Name,
    string IconPath,
    DeviceState State,
    bool IsDefault,
    float Volume,
    bool IsMuted)
{
    internal static MixerDevice From(Device d) =>
        new(d.Id, d.Name, d.IconPath, d.State, d.IsDefault, d.Volume, d.IsMuted);
}

/// <summary>An app's audio session on a device.</summary>
public sealed record MixerSession(
    string DeviceId,
    string SessionId,
    uint ProcessId,
    string Name,
    string IconPath,
    SessionState State,
    ControlCapability Control,
    bool IsSystemSounds,
    float Volume,
    bool IsMuted)
{
    /// <summary><see cref="DeviceId"/> and <see cref="SessionId"/> together;
    /// unique across devices.</summary>
    public string Key => DeviceId + "\u001f" + SessionId;

    /// <summary>True once the OS lets the app change this session.</summary>
    public bool IsControllable => Control == ControlCapability.Full;

    internal static MixerSession From(Session s) =>
        new(s.DeviceId, s.Id, s.ProcessId, s.Name, s.IconPath, s.State,
            s.Capability, s.IsSystemSounds, s.Volume, s.IsMuted);
}

/// <summary>A volume or mute command that did not apply.</summary>
public sealed class MixerCommandException(CommandStatus status)
    : Exception($"The mixer refused the change: {status}")
{
    /// <summary>Why it did not apply (never <see cref="CommandStatus.Ok"/>).</summary>
    public CommandStatus Status { get; } = status;
}

/// <summary>The keys <see cref="VmxDeckModel.Peaks"/> uses.</summary>
public static class PeakKeys
{
    /// <summary>The key of a device's peak.</summary>
    public static string Device(string deviceId) => "d\u001f" + deviceId;

    /// <summary>The key of a session's peak.</summary>
    public static string Session(string deviceId, string sessionId) =>
        "s\u001f" + deviceId + "\u001f" + sessionId;
}
