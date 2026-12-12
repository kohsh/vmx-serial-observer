// Tests of VmxDeckModel on the mock mixer.

using System.Collections.Concurrent;
using System.ComponentModel;
using System.Net.Sockets;
using VmxDeck.Bridge;
using Xunit;

namespace VmxDeck.Kit.Tests;

public sealed class VmxDeckModelTests : IDisposable
{
    // Stands in for the UI thread: the model posts its wake hops here and
    // the test runs them.
    private readonly ConcurrentQueue<Action> _posted = new();
    private readonly VmxDeckModel _model;

    public VmxDeckModelTests()
    {
        _model = new VmxDeckModel(mockMixer: true, post: _posted.Enqueue);
        Assert.True(_model.IsAvailable, _model.LastError);
    }

    public void Dispose() => _model.Dispose();

    private static HostSettings Quiet() => new() { SerialEnabled = false };

    /// <summary>Runs posted hops until <paramref name="done"/> holds, for up
    /// to three seconds.</summary>
    private bool PumpUntil(Func<bool> done)
    {
        var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(3);
        while (DateTime.UtcNow < deadline)
        {
            while (_posted.TryDequeue(out var action))
            {
                action();
            }
            if (done())
            {
                return true;
            }
            Thread.Sleep(5);
        }
        return done();
    }

    [Fact]
    public void ReadsTheMockMixerSorted()
    {
        Assert.True(_model.Start(Quiet()), _model.LastError);
        Assert.True(_model.IsRunning);
        Assert.Equal("Mock Speakers", _model.Devices[0].Name);
        Assert.True(_model.Devices[0].IsDefault);
        var sessions = _model.SessionsOn(_model.Devices[0]);
        Assert.Equal(["Mock Browser", "Mock Music"], sessions.Select(s => s.Name).ToArray());
        Assert.All(sessions, s => Assert.True(s.IsControllable));
        Assert.Equal(SerialSourceState.Off, _model.Serial.State);
    }

    [Fact]
    public void CommandsComeBackThroughTheWake()
    {
        Assert.True(_model.Start(Quiet()));
        List<string> changed = [];
        _model.PropertyChanged += (_, e) => changed.Add(e.PropertyName!);
        var speakers = _model.Devices[0];
        var music = _model.SessionsOn(speakers).Single(s => s.Name == "Mock Music");

        _model.SetVolume(speakers, 0.3F);
        _model.SetMuted(music, true);
        Assert.True(PumpUntil(() =>
            Math.Abs(_model.Devices[0].Volume - 0.3F) < 0.001F
            && _model.Sessions.Single(s => s.Key == music.Key).IsMuted));
        Assert.Contains(nameof(VmxDeckModel.Devices), changed);
        Assert.Contains(nameof(VmxDeckModel.Sessions), changed);

        var gone = speakers with { Id = "no-such-device" };
        var e = Assert.Throws<MixerCommandException>(() => _model.SetVolume(gone, 0.5F));
        Assert.Equal(CommandStatus.UnknownTarget, e.Status);
    }

    [Fact]
    public void PeaksFlowOnlyWhileActive()
    {
        Assert.True(_model.Start(Quiet()));
        var speakers = _model.Devices[0];
        var music = _model.SessionsOn(speakers).Single(s => s.Name == "Mock Music");
        _model.SetPeaksActive(true);
        Assert.True(PumpUntil(() =>
        {
            _model.PollPeaks();
            return _model.Peaks.ContainsKey(PeakKeys.Device(speakers.Id))
                && _model.Peaks.ContainsKey(PeakKeys.Session(music.DeviceId, music.SessionId));
        }));
        _model.SetPeaksActive(false);
        Assert.Empty(_model.Peaks);
    }

    [Fact]
    public void ListsNetworkClientsAndTheirSource()
    {
        Assert.True(_model.Start(Quiet() with { TcpEnabled = true, TcpPort = 0 }));
        Assert.Equal(NetworkSourceState.Listening, _model.Tcp.State);
        var port = int.Parse(_model.Tcp.Endpoint[(_model.Tcp.Endpoint.LastIndexOf(':') + 1)..]);

        using var client = new TcpClient();
        client.Connect("127.0.0.1", port);
        Assert.True(PumpUntil(() => _model.Clients.Any(c => c.Kind == ClientKind.Tcp)));
        Assert.StartsWith("127.0.0.1:", ConnectionText.ClientTitle(_model.Clients[0]));

        // Switching network clients off drops the client, but not the mixer.
        Assert.True(_model.Apply(_model.Settings with { TcpEnabled = false }));
        Assert.True(PumpUntil(() => _model.Clients.Count == 0));
        Assert.Equal(NetworkSourceState.Off, _model.Tcp.State);
        Assert.NotEmpty(_model.Devices);
    }

    [Fact]
    public async Task ServesTheWebMixerWhenAsked()
    {
        Assert.True(_model.Start(Quiet() with { WebEnabled = true, WebBindHost = HostSettings.Loopback, WebPort = 0 }));
        Assert.Equal(NetworkSourceState.Listening, _model.Web.State);
        var urls = LocalNetwork.WebMixerUrls(_model.Web.Endpoint, LocalNetwork.Ipv4Addresses());
        var url = Assert.Single(urls);

        using var socket = new System.Net.WebSockets.ClientWebSocket();
        await socket.ConnectAsync(new Uri(url.Replace("http://", "ws://") + "/ws"), CancellationToken.None);
        Assert.True(PumpUntil(() => _model.Clients.Any(c => c.Kind == ClientKind.Web)));

        Assert.True(_model.Apply(_model.Settings with { WebEnabled = false }));
        Assert.Equal(NetworkSourceState.Off, _model.Web.State);
        Assert.True(PumpUntil(() => _model.Clients.Count == 0));
    }

    [Fact]
    public void ReportsABadBind()
    {
        Assert.False(_model.Start(Quiet() with { TcpEnabled = true, TcpBindHost = "not-an-address" }));
        Assert.Equal(NetworkSourceState.Error, _model.Tcp.State);
        Assert.Equal("Error", ConnectionText.Network(_model.Tcp, "tcp://").Text);
        Assert.NotEqual("", _model.LastError);
    }

    [Fact]
    public void CoalescesWakesIntoOneHop()
    {
        Assert.True(_model.Start(Quiet()));
        var speakers = _model.Devices[0];
        for (var i = 0; i < 20; i++)
        {
            _model.SetVolume(speakers, i / 20.0F);
        }
        Thread.Sleep(100);
        Assert.InRange(_posted.Count, 1, 2);
    }

    [Fact]
    public void RaisesPropertyChangedOnlyForChanges()
    {
        Assert.True(_model.Start(Quiet()));
        List<string> changed = [];
        PropertyChangedEventHandler handler = (_, e) => changed.Add(e.PropertyName!);
        _model.PropertyChanged += handler;
        _model.Refresh();
        Assert.Empty(changed);
        _model.PropertyChanged -= handler;
    }
}
