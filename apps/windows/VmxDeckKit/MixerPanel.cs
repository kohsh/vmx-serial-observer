// What the flyout shows: one device at a time (the default unless the user
// picks another), its master row, and a row per app playing on it.

using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Runtime.CompilerServices;

namespace VmxDeck.Kit;

/// <summary>The flyout's mixer, kept in step with a <see cref="VmxDeckModel"/>.
/// Use it on the model's thread.</summary>
public sealed class MixerPanel : INotifyPropertyChanged, IDisposable
{
    private readonly VmxDeckModel _model;
    private string _selectedDeviceId = "";
    private MixerRow? _master;

    /// <summary>Follows <paramref name="model"/> until disposed.</summary>
    public MixerPanel(VmxDeckModel model)
    {
        _model = model;
        _model.PropertyChanged += OnModelChanged;
        Sync();
    }

    /// <inheritdoc/>
    public event PropertyChangedEventHandler? PropertyChanged;

    /// <summary>The devices to pick from, default first.</summary>
    public ObservableCollection<MixerDevice> Devices { get; } = [];

    /// <summary>The device shown; empty follows the default device.</summary>
    public string SelectedDeviceId
    {
        get => _selectedDeviceId;
        set
        {
            if (value == _selectedDeviceId)
            {
                return;
            }
            _selectedDeviceId = value;
            OnPropertyChanged();
            Sync();
        }
    }

    /// <summary>The device shown, if there is one.</summary>
    public MixerDevice? Device => ShownDevice();

    /// <summary>The shown device's master row; null with no devices.</summary>
    public MixerRow? Master { get => _master; private set { _master = value; OnPropertyChanged(); } }

    /// <summary>A row per app on the shown device.</summary>
    public ObservableCollection<MixerRow> Apps { get; } = [];

    /// <summary>The device's display name in the picker.</summary>
    public static string DeviceLabel(MixerDevice device) =>
        device.IsDefault ? device.Name + " (Default)" : device.Name;

    /// <summary>Copies the latest peaks into the rows (call after
    /// <see cref="VmxDeckModel.PollPeaks"/>).</summary>
    public void UpdatePeaks()
    {
        var peaks = _model.Peaks;
        if (Master is { } master)
        {
            master.Peak = PeakOf(peaks, PeakKeys.Device(master.Key), master.IsMuted);
        }
        foreach (var row in Apps)
        {
            var session = _model.Sessions.FirstOrDefault(s => s.Key == row.Key);
            row.Peak = session is null ? 0.0 : PeakOf(peaks, PeakKeys.Session(session.DeviceId, session.SessionId), row.IsMuted);
        }
    }

    /// <inheritdoc/>
    public void Dispose() => _model.PropertyChanged -= OnModelChanged;

    private static double PeakOf(IReadOnlyDictionary<string, float> peaks, string key, bool muted) =>
        !muted && peaks.TryGetValue(key, out var level) ? Math.Clamp(level, 0.0F, 1.0F) * 100.0 : 0.0;

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(VmxDeckModel.Devices) or nameof(VmxDeckModel.Sessions))
        {
            Sync();
        }
        else if (e.PropertyName == nameof(VmxDeckModel.Peaks))
        {
            UpdatePeaks();
        }
    }

    private MixerDevice? ShownDevice() =>
        _model.Devices.FirstOrDefault(d => d.Id == _selectedDeviceId)
        ?? _model.Devices.FirstOrDefault(d => d.IsDefault)
        ?? _model.Devices.FirstOrDefault();

    private void Sync()
    {
        if (!_model.Devices.SequenceEqual(Devices))
        {
            Devices.Clear();
            foreach (var d in _model.Devices)
            {
                Devices.Add(d);
            }
        }

        var device = ShownDevice();
        OnPropertyChanged(nameof(Device));
        if (device is null)
        {
            Master = null;
            Apps.Clear();
            return;
        }
        if (Master?.Key != device.Id)
        {
            var shown = device;
            Master = new MixerRow(
                device.Id, isDevice: true, "Volume",
                v => _model.SetVolume(shown, v), m => _model.SetMuted(shown, m));
        }
        Master!.Update("Volume", device.Volume, device.IsMuted, controllable: true);

        var sessions = _model.SessionsOn(device);
        // Keep the rows that are still there (a slider being dragged keeps
        // its row), drop the others, and add new ones in the model's order.
        for (var i = Apps.Count - 1; i >= 0; i--)
        {
            if (!sessions.Any(s => s.Key == Apps[i].Key))
            {
                Apps.RemoveAt(i);
            }
        }
        for (var i = 0; i < sessions.Count; i++)
        {
            var session = sessions[i];
            var index = IndexOf(session.Key);
            MixerRow row;
            if (index < 0)
            {
                var key = session.Key;
                row = new MixerRow(
                    key, isDevice: false, session.Name,
                    v => _model.SetVolume(Current(key), v), m => _model.SetMuted(Current(key), m));
                Apps.Insert(i, row);
            }
            else
            {
                row = Apps[index];
                if (index != i)
                {
                    Apps.Move(index, i);
                }
            }
            row.Update(session.Name, session.Volume, session.IsMuted, session.IsControllable, session.IconPath, session.ProcessId);
        }
        UpdatePeaks();
    }

    // The session as the model has it now (its ids never change).
    private MixerSession Current(string key) =>
        _model.Sessions.FirstOrDefault(s => s.Key == key)
        ?? throw new MixerCommandException(Bridge.CommandStatus.UnknownTarget);

    private int IndexOf(string key)
    {
        for (var i = 0; i < Apps.Count; i++)
        {
            if (Apps[i].Key == key)
            {
                return i;
            }
        }
        return -1;
    }

    private void OnPropertyChanged([CallerMemberName] string name = "") =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}
