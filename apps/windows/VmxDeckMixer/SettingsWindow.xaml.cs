// The settings window: launch at login, the serial port, network clients
// and the web mixer. Every change is saved and applied at once.

using System.ComponentModel;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using VmxDeck.Bridge;
using VmxDeck.Kit;

namespace VmxDeck.Mixer;

/// <summary>The app's settings, the same as the macOS app's.</summary>
public sealed partial class SettingsWindow : Window
{
    private readonly VmxDeckModel _model;
    private readonly SettingsStore _store;
    private readonly LaunchAtLogin _launch;
    // True until loaded: controls raise change events while being built.
    private bool _loading = true;

    /// <summary>Shows <paramref name="store"/>'s settings, applying changes
    /// to <paramref name="model"/>.</summary>
    public SettingsWindow(VmxDeckModel model, SettingsStore store, LaunchAtLogin launch)
    {
        InitializeComponent();
        _model = model;
        _store = store;
        _launch = launch;

        WindowChrome.ApplyBackdrop(this, Root, BackdropKind.Window);
        var scale = WindowChrome.Scale(this);
        AppWindow.Resize(new Windows.Graphics.SizeInt32((int)(520 * scale), (int)(760 * scale)));

        Load();
        _model.PropertyChanged += OnModelChanged;
        Closed += (_, _) => _model.PropertyChanged -= OnModelChanged;
        ShowWebStatus();
    }

    /// <summary>The window's content, for snapshots.</summary>
    public FrameworkElement SnapshotRoot => Root;

    private void Load()
    {
        _loading = true;
        var s = _store.Settings;
        LaunchAtLoginSwitch.IsOn = _launch.IsEnabled;
        SerialSwitch.IsOn = s.SerialEnabled;
        SerialPortBox.Text = s.SerialPort;
        TcpSwitch.IsOn = s.TcpEnabled;
        Select(TcpReach, s.TcpBindHost);
        TcpPortBox.Value = s.TcpPort;
        MaxClientsBox.Value = s.MaxTcpClients;
        WebSwitch.IsOn = s.WebEnabled;
        Select(WebReach, s.WebBindHost);
        WebPortBox.Value = s.WebPort;
        ShowEnabled();
        _loading = false;
    }

    private static void Select(ComboBox box, string bindHost) =>
        box.SelectedItem = box.Items.OfType<ComboBoxItem>()
            .FirstOrDefault(i => (string)i.Tag == bindHost) ?? box.Items[0];

    private static string Selected(ComboBox box) =>
        (box.SelectedItem as ComboBoxItem)?.Tag as string ?? HostSettings.Loopback;

    private static ushort Port(NumberBox box, ushort fallback) =>
        double.IsNaN(box.Value) ? fallback : (ushort)Math.Clamp(box.Value, 0, 65535);

    private void ShowEnabled()
    {
        SerialPortBox.IsEnabled = SerialSwitch.IsOn;
        TcpReach.IsEnabled = TcpPortBox.IsEnabled = MaxClientsBox.IsEnabled = TcpSwitch.IsOn;
        WebReach.IsEnabled = WebPortBox.IsEnabled = WebSwitch.IsOn;
    }

    private void Save()
    {
        if (_loading)
        {
            return;
        }
        var old = _store.Settings;
        var next = old with
        {
            SerialEnabled = SerialSwitch.IsOn,
            SerialPort = SerialPortBox.Text.Trim(),
            TcpEnabled = TcpSwitch.IsOn,
            TcpBindHost = Selected(TcpReach),
            TcpPort = Port(TcpPortBox, old.TcpPort),
            MaxTcpClients = double.IsNaN(MaxClientsBox.Value) ? old.MaxTcpClients : (uint)Math.Clamp(MaxClientsBox.Value, 1, 64),
            WebEnabled = WebSwitch.IsOn,
            WebBindHost = Selected(WebReach),
            WebPort = Port(WebPortBox, old.WebPort),
        };
        ShowEnabled();
        if (next == old)
        {
            return;
        }
        _store.Settings = next;
        _model.Apply(next);
    }

    private void OnChanged(object sender, RoutedEventArgs e) => Save();

    private void OnSelectionChanged(object sender, SelectionChangedEventArgs e) => Save();

    private void OnNumberChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => Save();

    private void OnLaunchAtLoginToggled(object sender, RoutedEventArgs e)
    {
        if (_loading)
        {
            return;
        }
        var exe = Environment.ProcessPath ?? "";
        if (!_launch.Set(LaunchAtLoginSwitch.IsOn, exe))
        {
            _loading = true;
            LaunchAtLoginSwitch.IsOn = _launch.IsEnabled;
            _loading = false;
        }
    }

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(VmxDeckModel.Web) or nameof(VmxDeckModel.Tcp) or nameof(VmxDeckModel.LastError))
        {
            ShowWebStatus();
        }
    }

    // The web mixer's URLs (as links) while it listens, and any source error.
    private void ShowWebStatus()
    {
        WebLinks.Children.Clear();
        if (_model.Web.State == NetworkSourceState.Listening)
        {
            foreach (var url in LocalNetwork.WebMixerUrls(_model.Web.Endpoint, LocalNetwork.Ipv4Addresses()))
            {
                WebLinks.Children.Add(new HyperlinkButton { Content = url, NavigateUri = new Uri(url), Padding = new Thickness(0, 4, 0, 4) });
            }
        }
        var errors = new[] { _model.Tcp, _model.Web }
            .Where(s => s.State == NetworkSourceState.Error && s.Error.Length > 0)
            .Select(s => s.Error)
            .ToList();
        ErrorText.Text = string.Join("\n", errors);
        ErrorText.Visibility = errors.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
    }
}
