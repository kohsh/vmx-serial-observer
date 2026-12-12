// The addresses this PC has on the local network, to tell the user where to
// open the web mixer.

using System.Net.NetworkInformation;
using System.Net.Sockets;

namespace VmxDeck.Kit;

/// <summary>Local addresses and web mixer URLs.</summary>
public static class LocalNetwork
{
    /// <summary>This PC's IPv4 addresses on its up, non-loopback interfaces,
    /// skipping link-local ones (169.254.x.x).</summary>
    public static IReadOnlyList<string> Ipv4Addresses()
    {
        List<string> addresses = [];
        foreach (var nic in NetworkInterface.GetAllNetworkInterfaces())
        {
            if (nic.OperationalStatus != OperationalStatus.Up
                || nic.NetworkInterfaceType == NetworkInterfaceType.Loopback)
            {
                continue;
            }
            foreach (var unicast in nic.GetIPProperties().UnicastAddresses)
            {
                if (unicast.Address.AddressFamily != AddressFamily.InterNetwork)
                {
                    continue;
                }
                var address = unicast.Address.ToString();
                if (!address.StartsWith("169.254.", StringComparison.Ordinal)
                    && !address.StartsWith("127.", StringComparison.Ordinal)
                    && !addresses.Contains(address))
                {
                    addresses.Add(address);
                }
            }
        }
        return addresses;
    }

    /// <summary>The URLs to open the web mixer at, for a listening endpoint
    /// such as <c>http://0.0.0.0:8080</c>: one per address when it listens on
    /// every interface, otherwise the endpoint itself.</summary>
    public static IReadOnlyList<string> WebMixerUrls(string endpoint, IReadOnlyList<string> addresses)
    {
        const string prefix = "http://0.0.0.0:";
        if (!endpoint.StartsWith(prefix, StringComparison.Ordinal))
        {
            return endpoint.Length == 0 ? [] : [endpoint];
        }
        var port = endpoint[prefix.Length..];
        return addresses.Select(a => $"http://{a}:{port}").ToList();
    }
}
