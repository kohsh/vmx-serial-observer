// The notification-area icon: click toggles the flyout, right-click offers
// Open, Settings and Quit.

using H.NotifyIcon;
using H.NotifyIcon.Core;
using Microsoft.UI;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.Win32;

namespace VmxDeck.Mixer;

/// <summary>The tray icon (H.NotifyIcon), drawn from the system icon font so
/// it needs no image files and matches the taskbar's light or dark theme.</summary>
internal sealed class TrayIcon : IDisposable
{
    // Segoe Fluent Icons / Segoe MDL2 Assets "Volume".
    private const string VolumeGlyph = "\uE767";

    private readonly TaskbarIcon _icon;

    public TrayIcon(Action toggle, Action open, Action settings, Action quit)
    {
        var menu = new MenuFlyout();
        menu.Items.Add(Item("Open VMX Deck", open));
        menu.Items.Add(Item("Settings…", settings));
        menu.Items.Add(new MenuFlyoutSeparator());
        menu.Items.Add(Item("Quit", quit));

        _icon = new TaskbarIcon
        {
            ToolTipText = "VMX Deck",
            IconSource = new GeneratedIconSource
            {
                Text = VolumeGlyph,
                FontFamily = new FontFamily("Segoe Fluent Icons,Segoe MDL2 Assets"),
                FontSize = 48,
                Foreground = new SolidColorBrush(TaskbarIsLight() ? Colors.Black : Colors.White),
            },
            ContextMenuMode = ContextMenuMode.PopupMenu,
            ContextFlyout = menu,
            NoLeftClickDelay = true,
            LeftClickCommand = new Command(toggle),
        };
        _icon.ForceCreate(enablesEfficiencyMode: false);
    }

    public void Dispose() => _icon.Dispose();

    private static MenuFlyoutItem Item(string text, Action action) =>
        new() { Text = text, Command = new Command(action) };

    /// <summary>True when the taskbar uses the light theme (Windows 10 1903
    /// and later; the taskbar is dark otherwise).</summary>
    private static bool TaskbarIsLight()
    {
        using var key = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
        return key?.GetValue("SystemUsesLightTheme") is int light && light != 0;
    }

    /// <summary>An always-enabled command.</summary>
    private sealed class Command(Action action) : System.Windows.Input.ICommand
    {
        public event EventHandler? CanExecuteChanged { add { } remove { } }

        public bool CanExecute(object? parameter) => true;

        public void Execute(object? parameter) => action();
    }
}
