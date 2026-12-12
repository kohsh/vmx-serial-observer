// The model the app's views read: the core's mixer and client state, kept
// current on the UI thread.

using System.ComponentModel;
using System.Runtime.CompilerServices;
using VmxDeck.Bridge;

namespace VmxDeck.Kit;

/// <summary>The app's view of the mixer and the client sources.</summary>
/// <remarks>
/// Use it on one thread (the UI thread). The core's wakes arrive on a
/// background thread; the model hands each to <c>post</c>, which must run it
/// on that thread (the app passes its DispatcherQueue; tests can pass
/// <c>a =&gt; a()</c> and call <see cref="Refresh"/>). At most one hop is in
/// flight at a time. Peaks are taken with <see cref="PollPeaks"/>, which the
/// app calls from a timer while its flyout is open.
/// </remarks>
public sealed class VmxDeckModel : INotifyPropertyChanged, IDisposable
{
    /// <summary>The peak period the flyout asks for while open (about 30 Hz).</summary>
    public const uint PeakPeriodMs = 33;

    private readonly VmxDeckCore? _core;
    private readonly Action<Action> _post;
    private int _wakePending;
    private bool _peaksActive;

    private IReadOnlyList<MixerDevice> _devices = [];
    private IReadOnlyList<MixerSession> _sessions = [];
    private IReadOnlyDictionary<string, float> _peaks = new Dictionary<string, float>();
    private SerialSource _serial = SerialSource.Off;
    private NetworkSource _tcp = NetworkSource.Off;
    private NetworkSource _web = NetworkSource.Off;
    private IReadOnlyList<ClientInfo> _clients = [];
    private HostSettings _settings = new();
    private bool _isRunning;
    private string _lastError = "";

    /// <summary>A model on the system mixer, or the synthetic mock mixer for
    /// demos, screenshots and tests.</summary>
    public VmxDeckModel(bool mockMixer, Action<Action> post)
    {
        _post = post;
        _core = VmxDeckCore.Create(mockMixer);
        if (_core is null)
        {
            _lastError = VmxDeckCore.LastCreateError;
            return;
        }
        _core.Wake += OnWake;
    }

    /// <inheritdoc/>
    public event PropertyChangedEventHandler? PropertyChanged;

    /// <summary>False if the mixer could not be created (see <see cref="LastError"/>).</summary>
    public bool IsAvailable => _core is not null;

    /// <summary>Output devices, default first.</summary>
    public IReadOnlyList<MixerDevice> Devices { get => _devices; private set => Set(ref _devices, value); }

    /// <summary>App sessions, by device, then name (system sounds last).</summary>
    public IReadOnlyList<MixerSession> Sessions { get => _sessions; private set => Set(ref _sessions, value); }

    /// <summary>Latest peak (0 to 1) per device and session; see <see cref="PeakKeys"/>.</summary>
    public IReadOnlyDictionary<string, float> Peaks { get => _peaks; private set => Set(ref _peaks, value); }

    /// <summary>The serial source.</summary>
    public SerialSource Serial { get => _serial; private set => Set(ref _serial, value); }

    /// <summary>The TCP source (network clients).</summary>
    public NetworkSource Tcp { get => _tcp; private set => Set(ref _tcp, value); }

    /// <summary>The web mixer source.</summary>
    public NetworkSource Web { get => _web; private set => Set(ref _web, value); }

    /// <summary>Connected clients, oldest first.</summary>
    public IReadOnlyList<ClientInfo> Clients { get => _clients; private set => Set(ref _clients, value); }

    /// <summary>The settings last started or applied.</summary>
    public HostSettings Settings { get => _settings; private set => Set(ref _settings, value); }

    /// <summary>True between <see cref="Start"/> and <see cref="Stop"/>.</summary>
    public bool IsRunning { get => _isRunning; private set => Set(ref _isRunning, value); }

    /// <summary>The last failure, for showing to the user; empty if none.</summary>
    public string LastError { get => _lastError; private set => Set(ref _lastError, value); }

    // ---- Lifecycle ----

    /// <summary>Starts the mixer and the client sources in <paramref name="settings"/>;
    /// false if a source failed (see <see cref="LastError"/>).</summary>
    public bool Start(HostSettings settings)
    {
        if (_core is null)
        {
            return false;
        }
        Settings = settings;
        var ok = _core.Start(settings.ToBridge());
        RefreshCore(force: true);
        return ok;
    }

    /// <summary>Stops the client sources and the mixer.</summary>
    public void Stop()
    {
        if (_core is null)
        {
            return;
        }
        SetPeaksActive(false);
        _core.Stop();
        RefreshCore(force: true);
    }

    /// <summary>Applies new settings, restarting only the sources that changed.</summary>
    public bool Apply(HostSettings settings)
    {
        if (_core is null)
        {
            return false;
        }
        Settings = settings;
        var ok = _core.ApplySettings(settings.ToBridge());
        RefreshCore(force: true);
        return ok;
    }

    /// <inheritdoc/>
    public void Dispose()
    {
        if (_core is null)
        {
            return;
        }
        _core.Wake -= OnWake;
        _core.Dispose();
    }

    // ---- Mixer commands ----

    /// <summary>Sets a device's volume (0 to 1).</summary>
    /// <exception cref="MixerCommandException">The mixer refused.</exception>
    public void SetVolume(MixerDevice device, float volume) =>
        Check(_core?.SetDeviceVolume(device.Id, volume));

    /// <summary>Mutes or unmutes a device.</summary>
    /// <exception cref="MixerCommandException">The mixer refused.</exception>
    public void SetMuted(MixerDevice device, bool muted) =>
        Check(_core?.SetDeviceMute(device.Id, muted));

    /// <summary>Sets a session's volume (0 to 1).</summary>
    /// <exception cref="MixerCommandException">The mixer refused.</exception>
    public void SetVolume(MixerSession session, float volume) =>
        Check(_core?.SetSessionVolume(session.DeviceId, session.SessionId, volume));

    /// <summary>Mutes or unmutes a session.</summary>
    /// <exception cref="MixerCommandException">The mixer refused.</exception>
    public void SetMuted(MixerSession session, bool muted) =>
        Check(_core?.SetSessionMute(session.DeviceId, session.SessionId, muted));

    /// <summary>The sessions playing on <paramref name="device"/>.</summary>
    public IReadOnlyList<MixerSession> SessionsOn(MixerDevice device) =>
        Sessions.Where(s => s.DeviceId == device.Id).ToList();

    // ---- Peaks ----

    /// <summary>Samples peaks while the flyout is open; off otherwise, so the
    /// app costs nothing in the tray.</summary>
    public void SetPeaksActive(bool active)
    {
        if (_core is null || active == _peaksActive)
        {
            return;
        }
        _peaksActive = active;
        _core.SetPeakPeriodMs(active ? PeakPeriodMs : 0U);
        if (!active)
        {
            Peaks = new Dictionary<string, float>();
        }
    }

    /// <summary>Takes the peaks sampled since the last call.</summary>
    public void PollPeaks()
    {
        if (_core is null)
        {
            return;
        }
        var batch = _core.TakePeaks();
        if (batch.Count == 0)
        {
            return;
        }
        var next = new Dictionary<string, float>(Peaks);
        foreach (var p in batch)
        {
            var key = p.Target == PeakTarget.Device
                ? PeakKeys.Device(p.DeviceId)
                : PeakKeys.Session(p.DeviceId, p.SessionId);
            next[key] = p.Level;
        }
        Peaks = next;
    }

    // ---- Refresh ----

    /// <summary>Re-reads whatever changed. Runs after each wake; public for tests.</summary>
    public void Refresh() => RefreshCore(force: false);

    private void RefreshCore(bool force)
    {
        if (_core is null)
        {
            return;
        }
        // The events only say that something changed; the snapshots are
        // small, so re-read them rather than replaying each event.
        if (_core.TakeMixerChanges() || force || Devices.Count == 0)
        {
            ReadMixer(_core.GetMixerSnapshot());
        }
        if (_core.TakeClientChanges() || force)
        {
            ReadClients(_core.GetClientSnapshot());
        }
        IsRunning = _core.IsRunning;
        LastError = _core.LastError;
    }

    private void ReadMixer(MixerSnapshot snapshot)
    {
        var devices = snapshot.Devices.Select(MixerDevice.From)
            .OrderBy(d => d.IsDefault ? 0 : 1)
            .ThenBy(d => d.Name, StringComparer.CurrentCultureIgnoreCase)
            .ToList();
        var sessions = snapshot.Sessions.Select(MixerSession.From)
            .OrderBy(s => s.DeviceId, StringComparer.Ordinal)
            .ThenBy(s => s.IsSystemSounds ? 1 : 0)
            .ThenBy(s => s.Name, StringComparer.CurrentCultureIgnoreCase)
            .ToList();
        if (!devices.SequenceEqual(Devices))
        {
            Devices = devices;
        }
        if (!sessions.SequenceEqual(Sessions))
        {
            Sessions = sessions;
        }
    }

    private void ReadClients(ClientSnapshot snapshot)
    {
        Serial = SerialSource.From(snapshot.Serial);
        Tcp = NetworkSource.From(snapshot.Tcp);
        Web = NetworkSource.From(snapshot.Web);
        var clients = snapshot.Clients.Select(ClientInfo.From).ToList();
        if (!clients.SequenceEqual(Clients))
        {
            Clients = clients;
        }
    }

    private void OnWake(object? sender, EventArgs e)
    {
        if (Interlocked.Exchange(ref _wakePending, 1) == 1)
        {
            return;
        }
        _post(() =>
        {
            Volatile.Write(ref _wakePending, 0);
            Refresh();
        });
    }

    private static void Check(CommandStatus? status)
    {
        var result = status ?? CommandStatus.BackendFailed;
        if (result != CommandStatus.Ok)
        {
            throw new MixerCommandException(result);
        }
    }

    private void Set<T>(ref T field, T value, [CallerMemberName] string name = "")
    {
        if (EqualityComparer<T>.Default.Equals(field, value))
        {
            return;
        }
        field = value;
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
    }
}
