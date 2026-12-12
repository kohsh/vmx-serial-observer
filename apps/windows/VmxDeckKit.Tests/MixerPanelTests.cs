// Tests of MixerPanel and MixerRow on the mock mixer.

using System.Collections.Concurrent;
using Xunit;

namespace VmxDeck.Kit.Tests;

public sealed class MixerPanelTests : IDisposable
{
    private readonly ConcurrentQueue<Action> _posted = new();
    private readonly VmxDeckModel _model;
    private readonly MixerPanel _panel;

    public MixerPanelTests()
    {
        _model = new VmxDeckModel(mockMixer: true, post: _posted.Enqueue);
        Assert.True(_model.Start(new HostSettings { SerialEnabled = false }), _model.LastError);
        _panel = new MixerPanel(_model);
    }

    public void Dispose()
    {
        _panel.Dispose();
        _model.Dispose();
    }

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
    public void ShowsTheDefaultDeviceAndItsApps()
    {
        Assert.Equal("mock-speakers", _panel.Device?.Id);
        Assert.Equal("Mock Speakers (Default)", MixerPanel.DeviceLabel(_panel.Device!));
        Assert.Equal(2, _panel.Devices.Count);
        var master = Assert.IsType<MixerRow>(_panel.Master);
        Assert.True(master.IsDevice);
        Assert.Equal(75.0, master.Volume, 3);
        Assert.Equal("75", master.Percent);
        Assert.Equal(["Mock Browser", "Mock Music"], _panel.Apps.Select(r => r.Title).ToArray());
    }

    [Fact]
    public void PickingADeviceShowsItsRows()
    {
        _panel.SelectedDeviceId = "mock-headphones";
        Assert.Equal("mock-headphones", _panel.Master?.Key);
        Assert.All(_panel.Apps, r => Assert.StartsWith("mock-headphones\u001f", r.Key));
        _panel.SelectedDeviceId = "";
        Assert.Equal("mock-speakers", _panel.Master?.Key);
    }

    [Fact]
    public void MovingASliderChangesTheMixer()
    {
        var music = _panel.Apps.Single(r => r.Title == "Mock Music");
        music.Volume = 40.0;
        _panel.Master!.IsMuted = true;
        Assert.True(PumpUntil(() =>
            _model.Sessions.Any(s => s.Name == "Mock Music" && Math.Abs(s.Volume - 0.4F) < 0.001F)
            && _model.Devices[0].IsMuted));
        Assert.Same(music, _panel.Apps.Single(r => r.Title == "Mock Music"));
        Assert.Equal("", music.LastError);
    }

    [Fact]
    public void ModelChangesUpdateTheRowsWithoutEchoing()
    {
        var master = _panel.Master!;
        var sent = 0;
        master.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(MixerRow.Volume))
            {
                sent++;
            }
        };
        _model.SetVolume(_model.Devices[0], 0.5F);
        Assert.True(PumpUntil(() => Math.Abs(master.Volume - 50.0) < 0.01));
        Assert.Equal(1, sent);
        Assert.Equal("50", master.Percent);
    }

    [Fact]
    public void MetersFollowThePeaksAndGoQuietWhenMuted()
    {
        _model.SetPeaksActive(true);
        Assert.True(PumpUntil(() =>
        {
            _model.PollPeaks();
            return _panel.Master!.Peak > 0.0 && _panel.Apps.Any(r => r.Peak > 0.0);
        }));
        var row = _panel.Apps.First(r => r.Peak > 0.0);
        row.IsMuted = true;
        _panel.UpdatePeaks();
        Assert.Equal(0.0, row.Peak);
    }
}
