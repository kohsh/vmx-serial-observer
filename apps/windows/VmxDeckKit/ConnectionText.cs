// The words and status colours the flyout's connections section shows; the
// same as the macOS app's.

using VmxDeck.Bridge;

namespace VmxDeck.Kit;

/// <summary>Which colour a status dot gets.</summary>
public enum StatusTone
{
    /// <summary>Off (grey).</summary>
    Off,

    /// <summary>Waiting or connecting (amber).</summary>
    Waiting,

    /// <summary>Working (green).</summary>
    Good,

    /// <summary>Failed (red).</summary>
    Bad,
}

/// <summary>A status as the flyout shows it.</summary>
public readonly record struct StatusText(string Text, StatusTone Tone);

/// <summary>Text for the connections section.</summary>
public static class ConnectionText
{
    /// <summary>The serial source's status.</summary>
    public static StatusText Serial(SerialSource source) => source.State switch
    {
        SerialSourceState.WaitingForDevice => new("Waiting for a device", StatusTone.Waiting),
        SerialSourceState.Serving => new("Connected", StatusTone.Good),
        _ => new("Off", StatusTone.Off),
    };

    /// <summary>A network source's status: its address while listening,
    /// without <paramref name="scheme"/> (<c>tcp://</c> or <c>http://</c>).</summary>
    public static StatusText Network(NetworkSource source, string scheme) => source.State switch
    {
        NetworkSourceState.Listening => new(source.Endpoint.Replace(scheme, "", StringComparison.Ordinal), StatusTone.Good),
        NetworkSourceState.Error => new("Error", StatusTone.Bad),
        _ => new("Off", StatusTone.Off),
    };

    /// <summary>A client's name: its USB device, else its address.</summary>
    public static string ClientTitle(ClientInfo client)
    {
        if (client.DeviceDescription.Length > 0)
        {
            return client.DeviceDescription;
        }
        return client.Endpoint
            .Replace("serial://", "", StringComparison.Ordinal)
            .Replace("tcp://", "", StringComparison.Ordinal)
            .Replace("ws://", "", StringComparison.Ordinal);
    }

    /// <summary>A client's state.</summary>
    public static StatusText ClientStatus(ClientInfo client) => client.State switch
    {
        ClientState.Connected => new("Connected", StatusTone.Good),
        ClientState.LinkUp => new("Linking", StatusTone.Waiting),
        _ => new("Waiting", StatusTone.Off),
    };

    /// <summary>A volume as the flyout shows it: <c>75</c> for 0.75.</summary>
    public static string Percent(float volume) =>
        ((int)MathF.Round(Math.Clamp(volume, 0.0F, 1.0F) * 100.0F)).ToString(System.Globalization.CultureInfo.CurrentCulture);
}
