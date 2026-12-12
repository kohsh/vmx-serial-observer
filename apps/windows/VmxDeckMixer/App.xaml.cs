// The app: one instance, a tray icon, the flyout and the settings window.

using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using VmxDeck.Kit;

namespace VmxDeck.Mixer;

/// <summary>VMX Deck for Windows.</summary>
/// <remarks>
/// Arguments: <c>--startup</c> (started at login: stay in the tray),
/// <c>--mock</c> (the synthetic mock mixer), <c>--snapshot &lt;png&gt;</c> and
/// <c>--snapshot-settings &lt;png&gt;</c> (render the flyout or the settings
/// window on the mock mixer to a PNG, then exit; for the README and CI).
/// </remarks>
public partial class App : Application
{
    private readonly string[] _args = Environment.GetCommandLineArgs().Skip(1).ToArray();
    private SingleInstance? _instance;
    private VmxDeckModel? _model;
    private SettingsStore? _store;
    private TrayIcon? _tray;
    private FlyoutWindow? _flyout;
    private SettingsWindow? _settingsWindow;

    /// <summary>Creates the app.</summary>
    public App()
    {
        InitializeComponent();
        UnhandledException += (_, e) => CrashLog.Write(e.Exception);
        AppDomain.CurrentDomain.UnhandledException += (_, e) => CrashLog.Write(e.ExceptionObject as Exception);
        TaskScheduler.UnobservedTaskException += (_, e) => CrashLog.Write(e.Exception);
        // XAML failures say only "XAML parsing failed"; these say what failed.
        DebugSettings.IsXamlResourceReferenceTracingEnabled = true;
        DebugSettings.IsBindingTracingEnabled = true;
        DebugSettings.XamlResourceReferenceFailed += (_, e) => CrashLog.WriteLine("XAML resource: " + e.Message);
        DebugSettings.BindingFailed += (_, e) => CrashLog.WriteLine("XAML binding: " + e.Message);
    }

    /// <summary>The flyout, the tray icon and the model live as long as the app.</summary>
    protected override async void OnLaunched(LaunchActivatedEventArgs args)
    {
        try
        {
            await LaunchAsync();
        }
        catch (Exception e)
        {
            // An async void method's exception would end the process with no
            // trace; log it first.
            CrashLog.Write(e);
            throw;
        }
    }

    private async Task LaunchAsync()
    {
        var snapshot = Argument("--snapshot");
        var settingsSnapshot = Argument("--snapshot-settings");
        var rendering = snapshot is not null || settingsSnapshot is not null;
        if (rendering)
        {
            // Snapshots run unattended (in CI): record every exception, as
            // one thrown inside XAML loading reaches us without its details.
            AppDomain.CurrentDomain.FirstChanceException += (_, e) => CrashLog.WriteLine("first chance: " + CrashLog.Describe(e.Exception));
        }
        var dispatcher = DispatcherQueue.GetForCurrentThread();

        if (!rendering)
        {
            // A second launch opens the running app's flyout and exits.
            _instance = new SingleInstance("VmxDeckMixer", () => dispatcher.TryEnqueue(ShowFlyout));
            if (!_instance.IsFirst)
            {
                _instance.SignalFirst();
                Exit();
                return;
            }
        }

        _store = rendering ? new SettingsStore(Path.Combine(Path.GetTempPath(), "vmxdeck-mixer-snapshot.json")) : new SettingsStore();
        _model = new VmxDeckModel(mockMixer: rendering || HasFlag("--mock"), post: a => dispatcher.TryEnqueue(() => a()));
        if (rendering)
        {
            _store.Settings = Snapshot.Settings;
        }
        _model.Start(_store.Settings);

        _flyout = new FlyoutWindow(_model, OpenSettings, Quit);
        if (snapshot is not null)
        {
            await Snapshot.RenderAsync(_flyout, snapshot);
            Quit();
            return;
        }
        if (settingsSnapshot is not null)
        {
            OpenSettings();
            await Snapshot.RenderAsync(_settingsWindow!, settingsSnapshot);
            Quit();
            return;
        }

        _tray = new TrayIcon(ToggleFlyout, ShowFlyout, OpenSettings, Quit);
        if (!HasFlag(LaunchAtLogin.StartupArgument))
        {
            ShowFlyout();
        }
    }

    private void ToggleFlyout() => _flyout?.Toggle();

    private void ShowFlyout() => _flyout?.ShowNearTray();

    private void OpenSettings()
    {
        _flyout?.HideFlyout();
        if (_settingsWindow is null)
        {
            _settingsWindow = new SettingsWindow(_model!, _store!, new LaunchAtLogin());
            _settingsWindow.Closed += (_, _) => _settingsWindow = null;
        }
        _settingsWindow.Activate();
    }

    private void Quit()
    {
        _settingsWindow?.Close();
        _flyout?.CloseForGood();
        _tray?.Dispose();
        _model?.Stop();
        _model?.Dispose();
        _instance?.Dispose();
        Exit();
    }

    private bool HasFlag(string flag) => _args.Contains(flag, StringComparer.OrdinalIgnoreCase);

    private string? Argument(string name)
    {
        var i = Array.FindIndex(_args, a => string.Equals(a, name, StringComparison.OrdinalIgnoreCase));
        return i >= 0 && i + 1 < _args.Length ? Path.GetFullPath(_args[i + 1]) : null;
    }
}
