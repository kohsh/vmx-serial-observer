// Tests of VmxDeck.Bridge.VmxDeckCore on the mock mixer: settings, the mixer model
// and commands, the wake event, peaks, and the TCP and web sources.

using System.Net.Sockets;
using VmxDeck.Bridge;
using Xunit;

namespace VmxDeck.Bridge.Tests;

public sealed class VmxDeckCoreTests : IDisposable
{
    private readonly VmxDeckCore _core;

    public VmxDeckCoreTests()
    {
        var core = VmxDeckCore.Create(true);
        Assert.True(core is not null, VmxDeckCore.LastCreateError);
        _core = core!;
    }

    public void Dispose() => _core.Dispose();

    /// <summary>Settings that start nothing but the mixer.</summary>
    private static Settings Quiet() => new() { SerialEnabled = false };

    /// <summary>Polls <paramref name="done"/> for up to three seconds.</summary>
    private static bool WaitUntil(Func<bool> done)
    {
        var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(3);
        while (DateTime.UtcNow < deadline)
        {
            if (done())
            {
                return true;
            }
            Thread.Sleep(5);
        }
        return done();
    }

    [Fact]
    public void NewSettingsHoldAppCoresDefaults()
    {
        var settings = new Settings();
        Assert.True(settings.SerialEnabled);
        Assert.Equal("", settings.SerialPort);
        Assert.Equal(115200U, settings.SerialBaudRate);
        Assert.False(settings.TcpEnabled);
        Assert.Equal("127.0.0.1", settings.TcpBindHost);
        Assert.Equal((ushort)9000, settings.TcpPort);
        Assert.Equal(8U, settings.MaxTcpClients);
        Assert.False(settings.WebEnabled);
        Assert.Equal("0.0.0.0", settings.WebBindHost);
        Assert.Equal((ushort)8080, settings.WebPort);
    }

    [Fact]
    public void SettingsRoundTripThroughUtf8()
    {
        var settings = Quiet();
        settings.SerialPort = "COM5 üß ♫";
        Assert.True(_core.Start(settings), _core.LastError);
        Assert.True(_core.IsRunning);
        Assert.Equal(settings.SerialPort, _core.CurrentSettings.SerialPort);
        _core.Stop();
        Assert.False(_core.IsRunning);
    }

    [Fact]
    public void ReadsTheMockMixer()
    {
        Assert.True(_core.Start(Quiet()), _core.LastError);
        var snapshot = _core.GetMixerSnapshot();
        var speakers = Assert.Single(snapshot.Devices, d => d.Id == "mock-speakers");
        Assert.Equal("Mock Speakers", speakers.Name);
        Assert.True(speakers.IsDefault);
        Assert.Equal(DeviceState.Active, speakers.State);
        Assert.Equal(0.75F, speakers.Volume, 3);
        Assert.Contains(snapshot.Sessions, s => s.DeviceId == "mock-speakers" && s.Id == "mock-music");
    }

    [Fact]
    public void CommandsChangeTheMixerAndRaiseWake()
    {
        using var woken = new ManualResetEventSlim();
        _core.Wake += (_, _) => woken.Set();
        Assert.True(_core.Start(Quiet()), _core.LastError);
        _core.TakeMixerChanges();
        woken.Reset();

        Assert.Equal(CommandStatus.Ok, _core.SetDeviceVolume("mock-speakers", 0.25F));
        Assert.Equal(CommandStatus.Ok, _core.SetSessionMute("mock-speakers", "mock-music", true));
        Assert.True(woken.Wait(TimeSpan.FromSeconds(3)), "Wake was raised");
        Assert.True(WaitUntil(() =>
        {
            var snapshot = _core.GetMixerSnapshot();
            return snapshot.Devices.Exists(d => d.Id == "mock-speakers" && Math.Abs(d.Volume - 0.25F) < 0.001F)
                && snapshot.Sessions.Exists(s => s.Id == "mock-music" && s.IsMuted);
        }));
        Assert.True(WaitUntil(_core.TakeMixerChanges));

        Assert.Equal(CommandStatus.UnknownTarget, _core.SetDeviceVolume("no-such-device", 0.5F));
        Assert.Equal(CommandStatus.UnknownTarget, _core.SetSessionVolume("mock-speakers", "nope", 0.5F));
        Assert.Equal(CommandStatus.InvalidValue, _core.SetDeviceVolume("mock-speakers", float.NaN));
    }

    [Fact]
    public void SamplesPeaksOnlyWhenAsked()
    {
        Assert.True(_core.Start(Quiet()), _core.LastError);
        _core.SetPeakPeriodMs(20);
        List<Peak> peaks = [];
        Assert.True(WaitUntil(() =>
        {
            peaks.AddRange(_core.TakePeaks());
            return peaks.Exists(p => p.Target == PeakTarget.Device)
                && peaks.Exists(p => p.Target == PeakTarget.Session);
        }));
        Assert.All(peaks, p => Assert.InRange(p.Level, 0.0F, 1.0F));
        Assert.Contains(peaks, p => p.Target == PeakTarget.Session && p.SessionId.Length > 0);
    }

    [Fact]
    public void ServesTcpClients()
    {
        var settings = Quiet();
        settings.TcpEnabled = true;
        settings.TcpPort = 0;
        Assert.True(_core.Start(settings), _core.LastError);
        var tcp = _core.GetClientSnapshot().Tcp;
        Assert.Equal(NetworkSourceState.Listening, tcp.State);
        Assert.StartsWith("tcp://127.0.0.1:", tcp.Endpoint);
        Assert.Equal(SerialSourceState.Off, _core.GetClientSnapshot().Serial.State);

        var port = int.Parse(tcp.Endpoint[(tcp.Endpoint.LastIndexOf(':') + 1)..]);
        using var client = new TcpClient();
        client.Connect("127.0.0.1", port);
        Assert.True(WaitUntil(() => _core.GetClientSnapshot().Clients.Exists(c => c.Kind == ClientKind.Tcp)));
        Assert.True(_core.TakeClientChanges());
    }

    [Fact]
    public async Task ServesTheWebMixerPage()
    {
        var settings = Quiet();
        settings.WebEnabled = true;
        settings.WebBindHost = "127.0.0.1";
        settings.WebPort = 0;
        Assert.True(_core.Start(settings), _core.LastError);
        var web = _core.GetClientSnapshot().Web;
        Assert.Equal(NetworkSourceState.Listening, web.State);
        Assert.StartsWith("http://127.0.0.1:", web.Endpoint);

        using var http = new HttpClient();
        var page = await http.GetStringAsync(web.Endpoint + "/");
        Assert.Contains("<html", page, StringComparison.OrdinalIgnoreCase);
    }

    [Fact]
    public void ReportsABadBind()
    {
        var settings = Quiet();
        settings.TcpEnabled = true;
        settings.TcpBindHost = "not-an-address";
        Assert.False(_core.Start(settings));
        Assert.Equal(NetworkSourceState.Error, _core.GetClientSnapshot().Tcp.State);
        Assert.NotEqual("", _core.LastError);
    }

    [Fact]
    public void ADisposedCoreAnswersHarmlessly()
    {
        var core = VmxDeckCore.Create(true)!;
        Assert.True(core.Start(Quiet()));
        core.Dispose();
        Assert.False(core.IsRunning);
        Assert.Empty(core.GetMixerSnapshot().Devices);
        Assert.Equal(CommandStatus.BackendFailed, core.SetDeviceVolume("mock-speakers", 0.5F));
        Assert.False(core.TakeMixerChanges());
        Assert.Empty(core.TakePeaks());
        Assert.Equal(SerialSourceState.Off, core.GetClientSnapshot().Serial.State);
    }
}
