// The settings the app keeps and applies to the core.

using VmxDeck.Bridge;

namespace VmxDeck.Kit;

/// <summary>Which client sources run, and where. Stored as JSON; anything
/// missing from what an older or newer version stored keeps its default.</summary>
public sealed record HostSettings
{
    /// <summary>The bind address that serves the local network.</summary>
    public const string AllInterfaces = "0.0.0.0";

    /// <summary>The bind address that serves this PC only.</summary>
    public const string Loopback = "127.0.0.1";

    /// <summary>Serve VMX Deck devices over USB serial.</summary>
    public bool SerialEnabled { get; init; } = true;

    /// <summary>A fixed serial port (<c>COM5</c>); empty auto-detects.</summary>
    public string SerialPort { get; init; } = "";

    /// <summary>Serve wire clients over TCP (network clients).</summary>
    public bool TcpEnabled { get; init; }

    /// <summary>The TCP bind address.</summary>
    public string TcpBindHost { get; init; } = Loopback;

    /// <summary>The TCP port.</summary>
    public ushort TcpPort { get; init; } = 9000;

    /// <summary>How many TCP clients (and browsers) may be connected at once.</summary>
    public uint MaxTcpClients { get; init; } = 8;

    /// <summary>Serve the web mixer page to phones and tablets.</summary>
    public bool WebEnabled { get; init; }

    /// <summary>The web mixer's bind address: the local network by default.</summary>
    public string WebBindHost { get; init; } = AllInterfaces;

    /// <summary>The web mixer's port.</summary>
    public ushort WebPort { get; init; } = 8080;

    /// <summary>The same settings in the bridge's type.</summary>
    public Settings ToBridge() => new()
    {
        SerialEnabled = SerialEnabled,
        SerialPort = SerialPort,
        TcpEnabled = TcpEnabled,
        TcpBindHost = TcpBindHost,
        TcpPort = TcpPort,
        MaxTcpClients = MaxTcpClients,
        WebEnabled = WebEnabled,
        WebBindHost = WebBindHost,
        WebPort = WebPort,
    };
}
