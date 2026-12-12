// Tests of the stored settings, launch at login, the web mixer URLs and the
// connection text.

using VmxDeck.Bridge;
using Xunit;

namespace VmxDeck.Kit.Tests;

public sealed class SettingsTests : IDisposable
{
    private readonly string _dir = Path.Combine(Path.GetTempPath(), "vmxdeck-kit-tests-" + Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_dir))
        {
            Directory.Delete(_dir, recursive: true);
        }
    }

    [Fact]
    public void DefaultsMatchTheCore()
    {
        var kit = new HostSettings().ToBridge();
        var core = new Settings();
        Assert.Equal(core.SerialEnabled, kit.SerialEnabled);
        Assert.Equal(core.SerialPort, kit.SerialPort);
        Assert.Equal(core.TcpEnabled, kit.TcpEnabled);
        Assert.Equal(core.TcpBindHost, kit.TcpBindHost);
        Assert.Equal(core.TcpPort, kit.TcpPort);
        Assert.Equal(core.MaxTcpClients, kit.MaxTcpClients);
        Assert.Equal(core.WebEnabled, kit.WebEnabled);
        Assert.Equal(core.WebBindHost, kit.WebBindHost);
        Assert.Equal(core.WebPort, kit.WebPort);
    }

    [Fact]
    public void StoresAndReloadsSettings()
    {
        var path = Path.Combine(_dir, "settings.json");
        var store = new SettingsStore(path);
        Assert.Equal(new HostSettings(), store.Settings);
        Assert.False(File.Exists(path), "nothing is written until something changes");

        store.Settings = store.Settings with { WebEnabled = true, WebPort = 8181, SerialPort = "COM7" };
        Assert.True(File.Exists(path));
        var reloaded = new SettingsStore(path).Settings;
        Assert.True(reloaded.WebEnabled);
        Assert.Equal((ushort)8181, reloaded.WebPort);
        Assert.Equal("COM7", reloaded.SerialPort);
    }

    [Fact]
    public void OlderAndBrokenFilesKeepTheDefaults()
    {
        Directory.CreateDirectory(_dir);
        var path = Path.Combine(_dir, "settings.json");
        File.WriteAllText(path, """{ "TcpEnabled": true, "SomethingNewer": 3 }""");
        var older = new SettingsStore(path).Settings;
        Assert.True(older.TcpEnabled);
        Assert.False(older.WebEnabled);
        Assert.Equal((ushort)8080, older.WebPort);

        File.WriteAllText(path, "{ not json");
        Assert.Equal(new HostSettings(), new SettingsStore(path).Settings);
    }

    [Fact]
    public void LaunchAtLoginWritesTheRunKey()
    {
        var keyPath = @"Software\VmxDeckKitTests\" + Guid.NewGuid().ToString("N");
        var launch = new LaunchAtLogin(keyPath, "VMX Deck");
        try
        {
            Assert.False(launch.IsEnabled);
            Assert.True(launch.Set(true, @"C:\Program Files\VMX Deck\VmxDeckMixer.exe"));
            Assert.True(launch.IsEnabled);
            Assert.Equal("\"C:\\Program Files\\VMX Deck\\VmxDeckMixer.exe\" --startup", launch.Command);
            Assert.True(launch.Set(false, ""));
            Assert.False(launch.IsEnabled);
            Assert.True(launch.Set(false, ""), "turning it off twice is fine");
        }
        finally
        {
            Microsoft.Win32.Registry.CurrentUser.DeleteSubKeyTree(@"Software\VmxDeckKitTests", throwOnMissingSubKey: false);
        }
    }

    [Fact]
    public void ListsTheWebMixerUrls()
    {
        Assert.Equal(
            ["http://192.168.1.20:8080", "http://10.0.0.5:8080"],
            LocalNetwork.WebMixerUrls("http://0.0.0.0:8080", ["192.168.1.20", "10.0.0.5"]));
        Assert.Equal(["http://127.0.0.1:9123"], LocalNetwork.WebMixerUrls("http://127.0.0.1:9123", ["192.168.1.20"]));
        Assert.Empty(LocalNetwork.WebMixerUrls("", ["192.168.1.20"]));
        Assert.All(LocalNetwork.Ipv4Addresses(), a => Assert.False(a.StartsWith("127.", StringComparison.Ordinal)));
    }

    [Fact]
    public void DescribesSourcesAndClients()
    {
        Assert.Equal(new StatusText("Off", StatusTone.Off), ConnectionText.Serial(SerialSource.Off));
        Assert.Equal(
            new StatusText("Waiting for a device", StatusTone.Waiting),
            ConnectionText.Serial(new SerialSource(SerialSourceState.WaitingForDevice, "serial://auto@115200")));
        Assert.Equal(
            new StatusText("127.0.0.1:9000", StatusTone.Good),
            ConnectionText.Network(new NetworkSource(NetworkSourceState.Listening, "tcp://127.0.0.1:9000", ""), "tcp://"));
        Assert.Equal(
            new StatusText("0.0.0.0:8080", StatusTone.Good),
            ConnectionText.Network(new NetworkSource(NetworkSourceState.Listening, "http://0.0.0.0:8080", ""), "http://"));

        var serial = new ClientInfo(1, ClientKind.Serial, ClientState.Connected, "serial://COM5@115200", "VMX Deck (sn=VXD-0001)", 3, "");
        Assert.Equal("VMX Deck (sn=VXD-0001)", ConnectionText.ClientTitle(serial));
        Assert.Equal(new StatusText("Connected", StatusTone.Good), ConnectionText.ClientStatus(serial));
        var browser = new ClientInfo(2, ClientKind.Web, ClientState.LinkUp, "ws://192.168.1.30:51234", "", 0, "");
        Assert.Equal("192.168.1.30:51234", ConnectionText.ClientTitle(browser));
        Assert.Equal(StatusTone.Waiting, ConnectionText.ClientStatus(browser).Tone);

        Assert.Equal("75", ConnectionText.Percent(0.75F));
        Assert.Equal("100", ConnectionText.Percent(1.4F));
        Assert.Equal("0", ConnectionText.Percent(-0.2F));
    }
}
