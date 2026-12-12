// One row of the flyout: a device's master volume or an app's.

using System.ComponentModel;
using System.Runtime.CompilerServices;

namespace VmxDeck.Kit;

/// <summary>A volume row the flyout binds to: title, slider (0 to 100), mute
/// and peak meter (0 to 100).</summary>
/// <remarks>
/// Setting <see cref="Volume"/> or <see cref="IsMuted"/> from the UI sends
/// the change to the mixer; <see cref="MixerPanel"/> updates the row from
/// the model without sending anything back.
/// </remarks>
public sealed class MixerRow : INotifyPropertyChanged
{
    private readonly Action<float> _setVolume;
    private readonly Action<bool> _setMuted;
    private string _title;
    private string _iconPath = "";
    private uint _processId;
    private double _volume;
    private bool _isMuted;
    private double _peak;
    private bool _isControllable = true;
    private bool _updating;

    internal MixerRow(string key, bool isDevice, string title, Action<float> setVolume, Action<bool> setMuted)
    {
        Key = key;
        IsDevice = isDevice;
        _title = title;
        _setVolume = setVolume;
        _setMuted = setMuted;
    }

    /// <inheritdoc/>
    public event PropertyChangedEventHandler? PropertyChanged;

    /// <summary>The device id, or <see cref="MixerSession.Key"/>.</summary>
    public string Key { get; }

    /// <summary>True for a device's master row.</summary>
    public bool IsDevice { get; }

    /// <summary>The app's (or "Volume" for the device row) name.</summary>
    public string Title { get => _title; private set => Set(ref _title, value); }

    /// <summary>The app's icon, if the OS gave one.</summary>
    public string IconPath { get => _iconPath; private set => Set(ref _iconPath, value); }

    /// <summary>The app's process, for its executable's icon; 0 for a device.</summary>
    public uint ProcessId { get => _processId; private set => Set(ref _processId, value); }

    /// <summary>0 to 100. Setting it changes the mixer.</summary>
    public double Volume
    {
        get => _volume;
        set
        {
            var clamped = Math.Clamp(value, 0.0, 100.0);
            if (!Set(ref _volume, clamped))
            {
                return;
            }
            OnPropertyChanged(nameof(Percent));
            if (!_updating)
            {
                Send(() => _setVolume((float)(clamped / 100.0)));
            }
        }
    }

    /// <summary>The volume as text: <c>75</c>.</summary>
    public string Percent => ConnectionText.Percent((float)(_volume / 100.0));

    /// <summary>Muted. Setting it changes the mixer.</summary>
    public bool IsMuted
    {
        get => _isMuted;
        set
        {
            if (Set(ref _isMuted, value) && !_updating)
            {
                Send(() => _setMuted(value));
            }
        }
    }

    /// <summary>The latest peak, 0 to 100; 0 while muted.</summary>
    public double Peak { get => _peak; internal set => Set(ref _peak, value); }

    /// <summary>False until the OS lets the app change this session.</summary>
    public bool IsControllable { get => _isControllable; private set => Set(ref _isControllable, value); }

    /// <summary>The last command the mixer refused, if any.</summary>
    public string LastError { get; private set; } = "";

    internal void Update(string title, float volume, bool muted, bool controllable, string iconPath = "", uint processId = 0)
    {
        _updating = true;
        try
        {
            Title = title;
            Volume = volume * 100.0;
            IsMuted = muted;
            IsControllable = controllable;
            IconPath = iconPath;
            ProcessId = processId;
        }
        finally
        {
            _updating = false;
        }
    }

    private void Send(Action command)
    {
        try
        {
            command();
            LastError = "";
        }
        catch (MixerCommandException e)
        {
            // The model's next refresh puts the row back as it really is.
            LastError = e.Message;
        }
    }

    private bool Set<T>(ref T field, T value, [CallerMemberName] string name = "")
    {
        if (EqualityComparer<T>.Default.Equals(field, value))
        {
            return false;
        }
        field = value;
        OnPropertyChanged(name);
        return true;
    }

    private void OnPropertyChanged(string name) => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}
