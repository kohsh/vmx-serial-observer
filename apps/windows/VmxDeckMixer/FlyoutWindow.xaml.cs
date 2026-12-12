// The volume flyout: a borderless window above the tray, open while it has
// focus, like the Windows 11 volume flyout.

using System.Collections.Specialized;
using System.ComponentModel;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using VmxDeck.Bridge;
using VmxDeck.Kit;
using Windows.Graphics;

namespace VmxDeck.Mixer;

/// <summary>The mixer flyout and the connections section.</summary>
public sealed partial class FlyoutWindow : Window
{
    private const double WidthDip = 380;
    private const double EdgeDip = 12;
    // A click on the tray icon first takes focus from the flyout (hiding it);
    // that click must not open it again straight away.
    private static readonly TimeSpan s_reopenGuard = TimeSpan.FromMilliseconds(300);

    private readonly VmxDeckModel _model;
    private readonly MixerPanel _panel;
    private readonly Action _openSettings;
    private readonly Action _quit;
    private readonly DispatcherQueueTimer _peakTimer;
    private bool _isOpen;
    private bool _closing;
    private bool _pickingDevice;
    private DateTime _hiddenAt = DateTime.MinValue;

    /// <summary>Builds the (hidden) flyout over <paramref name="model"/>.</summary>
    public FlyoutWindow(VmxDeckModel model, Action openSettings, Action quit)
    {
        InitializeComponent();
        _model = model;
        _openSettings = openSettings;
        _quit = quit;
        _panel = new MixerPanel(model);

        AppWindow.SetPresenter(OverlappedPresenter.CreateForContextMenu());
        AppWindow.IsShownInSwitchers = false;
        AppWindow.Closing += (_, e) =>
        {
            if (!_closing)
            {
                e.Cancel = true;
                HideFlyout();
            }
        };
        WindowChrome.ApplyBackdrop(this, Root, BackdropKind.Flyout);
        WindowChrome.RoundCorners(this);
        Activated += OnActivated;

        _peakTimer = DispatcherQueue.CreateTimer();
        _peakTimer.Interval = TimeSpan.FromMilliseconds(VmxDeckModel.PeakPeriodMs);
        _peakTimer.Tick += (_, _) => _model.PollPeaks();

        _panel.PropertyChanged += OnPanelChanged;
        _panel.Devices.CollectionChanged += (_, _) => ShowDevices();
        _panel.Apps.CollectionChanged += OnAppsChanged;
        _model.PropertyChanged += OnModelChanged;
        ShowDevices();
        MasterRow.Row = _panel.Master;
        ShowApps();
        ShowConnections();
        ShowNotice();
    }

    /// <summary>Keeps the flyout open when it loses focus (for snapshots).</summary>
    public bool KeepOpen { get; set; }

    /// <summary>True while the flyout is on screen.</summary>
    public bool IsOpen => _isOpen;

    /// <summary>The flyout's content, for snapshots.</summary>
    public FrameworkElement SnapshotRoot => Root;

    /// <summary>Opens the flyout if closed, closes it if open.</summary>
    public void Toggle()
    {
        if (_isOpen)
        {
            HideFlyout();
        }
        else if (DateTime.UtcNow - _hiddenAt > s_reopenGuard)
        {
            ShowNearTray();
        }
    }

    /// <summary>Opens the flyout in the corner of the work area next to the
    /// notification area, and starts its meters.</summary>
    public void ShowNearTray()
    {
        _model.SetPeaksActive(true);
        _peakTimer.Start();
        PlaceNearTray();
        AppWindow.Show();
        Activate();
        _isOpen = true;
        // Content can change size while hidden; place it again once laid out.
        DispatcherQueue.TryEnqueue(DispatcherQueuePriority.Low, PlaceNearTray);
    }

    /// <summary>Hides the flyout and stops its meters.</summary>
    public void HideFlyout()
    {
        if (!_isOpen)
        {
            return;
        }
        _isOpen = false;
        _hiddenAt = DateTime.UtcNow;
        _peakTimer.Stop();
        _model.SetPeaksActive(false);
        AppWindow.Hide();
    }

    /// <summary>Closes the window when the app quits.</summary>
    public void CloseForGood()
    {
        _closing = true;
        _peakTimer.Stop();
        _model.PropertyChanged -= OnModelChanged;
        _panel.Dispose();
        Close();
    }

    private void PlaceNearTray()
    {
        var scale = WindowChrome.Scale(this);
        var area = DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Primary).WorkArea;
        var maxHeight = area.Height * 0.85 / scale;
        AppScroller.MaxHeight = Math.Max(120.0, maxHeight - 260.0);
        Root.Measure(new Windows.Foundation.Size(WidthDip, double.PositiveInfinity));
        var width = (int)Math.Ceiling(WidthDip * scale);
        var height = (int)Math.Ceiling(Math.Min(Root.DesiredSize.Height, maxHeight) * scale);
        var edge = (int)Math.Round(EdgeDip * scale);
        // Windows keeps the tray at the end of the taskbar: bottom right for
        // the usual taskbar, and the work area already leaves the taskbar out.
        AppWindow.MoveAndResize(new RectInt32(
            area.X + area.Width - width - edge,
            area.Y + area.Height - height - edge,
            width,
            height));
    }

    private void OnActivated(object sender, WindowActivatedEventArgs args)
    {
        if (args.WindowActivationState == WindowActivationState.Deactivated && !KeepOpen)
        {
            HideFlyout();
        }
    }

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e)
    {
        switch (e.PropertyName)
        {
            case nameof(VmxDeckModel.Serial):
            case nameof(VmxDeckModel.Tcp):
            case nameof(VmxDeckModel.Web):
            case nameof(VmxDeckModel.Clients):
                ShowConnections();
                break;
            case nameof(VmxDeckModel.LastError):
                ShowNotice();
                break;
        }
    }

    private void OnPanelChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(MixerPanel.Master))
        {
            MasterRow.Row = _panel.Master;
        }
        else if (e.PropertyName == nameof(MixerPanel.Device))
        {
            SelectShownDevice();
        }
    }

    private void ShowDevices()
    {
        _pickingDevice = true;
        DevicePicker.Items.Clear();
        foreach (var device in _panel.Devices)
        {
            DevicePicker.Items.Add(new ComboBoxItem { Content = MixerPanel.DeviceLabel(device), Tag = device.Id });
        }
        _pickingDevice = false;
        SelectShownDevice();
    }

    private void SelectShownDevice()
    {
        var id = _panel.Device?.Id;
        _pickingDevice = true;
        DevicePicker.SelectedItem = DevicePicker.Items.OfType<ComboBoxItem>().FirstOrDefault(i => (string)i.Tag == id);
        _pickingDevice = false;
    }

    private void OnDevicePicked(object sender, SelectionChangedEventArgs e)
    {
        if (!_pickingDevice && DevicePicker.SelectedItem is ComboBoxItem item)
        {
            _panel.SelectedDeviceId = (string)item.Tag;
        }
    }

    private void OnAppsChanged(object? sender, NotifyCollectionChangedEventArgs e) => ShowApps();

    // Keeps a view per row (by key) so a slider being dragged is not rebuilt.
    private void ShowApps()
    {
        Dictionary<string, MixerRowView> views = [];
        foreach (var existing in AppRows.Children.OfType<MixerRowView>())
        {
            if (existing.Row is { } shown)
            {
                views[shown.Key] = existing;
            }
        }
        AppRows.Children.Clear();
        foreach (var row in _panel.Apps)
        {
            if (views.Remove(row.Key, out var view))
            {
                view.Row = row;
            }
            else
            {
                view = new MixerRowView { Row = row };
            }
            AppRows.Children.Add(view);
        }
        // Views whose apps are gone stop following their rows.
        foreach (var gone in views.Values)
        {
            gone.Row = null;
        }
        if (_isOpen)
        {
            PlaceNearTray();
        }
    }

    private void ShowNotice()
    {
        Notice.Text = _model.LastError;
        Notice.Visibility = _model.LastError.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private void ShowConnections()
    {
        Connections.Children.Clear();
        Connections.Children.Add(new TextBlock { Text = "Connections", Style = Style("BodyStrongTextBlockStyle") });
        Connections.Children.Add(SourceRow("\uE88E", "VMX Deck devices (USB)", ConnectionText.Serial(_model.Serial)));
        Connections.Children.Add(SourceRow("\uE968", "Network clients", ConnectionText.Network(_model.Tcp, "tcp://")));
        Connections.Children.Add(SourceRow("\uE774", "Web mixer", ConnectionText.Network(_model.Web, "http://")));
        foreach (var client in _model.Clients)
        {
            var row = SourceRow(Glyph(client.Kind), ConnectionText.ClientTitle(client), ConnectionText.ClientStatus(client));
            row.Margin = new Thickness(22, 0, 0, 0);
            Connections.Children.Add(row);
        }
        foreach (var source in new[] { _model.Tcp, _model.Web })
        {
            if (source.State == NetworkSourceState.Error && source.Error.Length > 0)
            {
                Connections.Children.Add(new TextBlock
                {
                    Text = source.Error,
                    TextWrapping = TextWrapping.Wrap,
                    Foreground = Brush(StatusTone.Bad),
                    Style = Style("CaptionTextBlockStyle"),
                });
            }
        }
        if (_isOpen)
        {
            PlaceNearTray();
        }
    }

    private static Grid SourceRow(string glyph, string title, StatusText status)
    {
        var grid = new Grid { ColumnSpacing = 8 };
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(16) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

        var icon = new FontIcon { Glyph = glyph, FontSize = 14, Opacity = 0.7 };
        var name = new TextBlock { Text = title, TextTrimming = TextTrimming.CharacterEllipsis, VerticalAlignment = VerticalAlignment.Center };
        var dot = new Microsoft.UI.Xaml.Shapes.Ellipse { Width = 7, Height = 7, Fill = Brush(status.Tone), VerticalAlignment = VerticalAlignment.Center };
        var text = new TextBlock { Text = status.Text, Opacity = 0.7, VerticalAlignment = VerticalAlignment.Center };
        Grid.SetColumn(name, 1);
        Grid.SetColumn(dot, 2);
        Grid.SetColumn(text, 3);
        grid.Children.Add(icon);
        grid.Children.Add(name);
        grid.Children.Add(dot);
        grid.Children.Add(text);
        return grid;
    }

    private static string Glyph(ClientKind kind) => kind switch
    {
        ClientKind.Tcp => "\uE968",
        ClientKind.Web => "\uE774",
        _ => "\uE88E",
    };

    private static Brush Brush(StatusTone tone) => (Brush)Application.Current.Resources[tone switch
    {
        StatusTone.Good => "VmxDeckGoodBrush",
        StatusTone.Waiting => "VmxDeckWaitingBrush",
        StatusTone.Bad => "VmxDeckBadBrush",
        _ => "VmxDeckOffBrush",
    }];

    private static Style Style(string key) => (Style)Application.Current.Resources[key];

    private void OnSettingsClick(object sender, RoutedEventArgs e) => _openSettings();

    private void OnQuitClick(object sender, RoutedEventArgs e) => _quit();
}
