// Value types for the client sources and clients, converted from the
// bridge's types.

using VmxDeck.Bridge;

namespace VmxDeck.Kit;

/// <summary>The serial source: VMX Deck devices on USB serial ports.</summary>
public sealed record SerialSource(SerialSourceState State, string Endpoint)
{
    /// <summary>The source before the host starts.</summary>
    public static SerialSource Off { get; } = new(SerialSourceState.Off, "");

    internal static SerialSource From(SerialSourceStatus s) => new(s.State, s.Endpoint);
}

/// <summary>A network source: TCP wire clients, or the web mixer.</summary>
/// <param name="State">Off, listening or failed.</param>
/// <param name="Endpoint"><c>tcp://host:port</c> (or <c>http://</c> for the
/// web mixer) once listening.</param>
/// <param name="Error">Why listening failed.</param>
public sealed record NetworkSource(NetworkSourceState State, string Endpoint, string Error)
{
    /// <summary>The source before the host starts.</summary>
    public static NetworkSource Off { get; } = new(NetworkSourceState.Off, "", "");

    internal static NetworkSource From(NetworkSourceStatus s) => new(s.State, s.Endpoint, s.Error);
}

/// <summary>One connected (or connecting) client.</summary>
public sealed record ClientInfo(
    ulong Id,
    ClientKind Kind,
    ClientState State,
    string Endpoint,
    string DeviceDescription,
    uint Epoch,
    string LastReason)
{
    internal static ClientInfo From(ClientStatus c) =>
        new(c.Id, c.Kind, c.State, c.Endpoint, c.DeviceDescription, c.Epoch, c.LastReason);
}
