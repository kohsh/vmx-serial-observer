// Backdrops and window styling that work on Windows 10 and 11.

using System.Runtime.InteropServices;
using Microsoft.UI.Composition.SystemBackdrops;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;

namespace VmxDeck.Mixer;

/// <summary>Which backdrop a window gets.</summary>
internal enum BackdropKind
{
    /// <summary>Mica (Windows 11), else acrylic, else solid: for the settings window.</summary>
    Window,

    /// <summary>Acrylic, else solid, like the Windows 11 volume flyout.</summary>
    Flyout,
}

internal static class WindowChrome
{
    private const int DwmwaWindowCornerPreference = 33;
    private const int DwmwcpRound = 2;

    /// <summary>Gives <paramref name="window"/> the best backdrop this
    /// Windows offers; with none, <paramref name="root"/> gets the theme's
    /// solid background instead. Returns false for the solid fallback.</summary>
    public static bool ApplyBackdrop(Window window, FrameworkElement root, BackdropKind kind)
    {
        if (kind == BackdropKind.Window && MicaController.IsSupported())
        {
            window.SystemBackdrop = new MicaBackdrop();
            return true;
        }
        if (DesktopAcrylicController.IsSupported())
        {
            window.SystemBackdrop = new DesktopAcrylicBackdrop();
            return true;
        }
        if (root is Microsoft.UI.Xaml.Controls.Panel panel
            && Application.Current.Resources.TryGetValue("SolidBackgroundFillColorBaseBrush", out var brush))
        {
            panel.Background = (Brush)brush;
        }
        return false;
    }

    /// <summary>Asks for rounded corners (Windows 11; Windows 10 ignores it).</summary>
    public static void RoundCorners(Window window)
    {
        var hwnd = WinRT.Interop.WindowNative.GetWindowHandle(window);
        var preference = DwmwcpRound;
        _ = DwmSetWindowAttribute(hwnd, DwmwaWindowCornerPreference, ref preference, sizeof(int));
    }

    /// <summary>The window's scale: 1.0 at 96 DPI.</summary>
    public static double Scale(Window window)
    {
        var hwnd = WinRT.Interop.WindowNative.GetWindowHandle(window);
        var dpi = GetDpiForWindow(hwnd);
        return dpi == 0 ? 1.0 : dpi / 96.0;
    }

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(nint hwnd, int attribute, ref int value, int size);

    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(nint hwnd);
}
