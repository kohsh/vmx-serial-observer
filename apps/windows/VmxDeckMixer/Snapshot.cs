// Renders the flyout or the settings window to a PNG, on the mock mixer:
// for the README's screenshot, and as a smoke test of the UI in CI.

using System.Runtime.InteropServices.WindowsRuntime;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using VmxDeck.Kit;
using Windows.Graphics.Imaging;
using Windows.Storage.Streams;

namespace VmxDeck.Mixer;

internal static class Snapshot
{
    /// <summary>What a snapshot shows: no serial port, and the network
    /// sources listening on this PC (on ports the OS picks).</summary>
    public static HostSettings Settings { get; } = new()
    {
        SerialEnabled = false,
        TcpEnabled = true,
        TcpBindHost = HostSettings.Loopback,
        TcpPort = 0,
        WebEnabled = true,
        WebBindHost = HostSettings.Loopback,
        WebPort = 0,
    };

    public static async Task RenderAsync(FlyoutWindow flyout, string path)
    {
        flyout.KeepOpen = true;
        flyout.ShowNearTray();
        await RenderAsync(flyout.SnapshotRoot, path);
    }

    public static async Task RenderAsync(SettingsWindow window, string path)
    {
        window.Activate();
        await RenderAsync(window.SnapshotRoot, path);
    }

    private static async Task RenderAsync(FrameworkElement root, string path)
    {
        // The backdrop is not part of the visual tree, so paint the theme's
        // background behind the content; then let layout and a few peak
        // frames settle.
        if (root is Panel panel && Application.Current.Resources.TryGetValue("SolidBackgroundFillColorBaseBrush", out var brush))
        {
            panel.Background = (Brush)brush;
        }
        await Task.Delay(TimeSpan.FromMilliseconds(800));

        var bitmap = new RenderTargetBitmap();
        await bitmap.RenderAsync(root);
        var pixels = (await bitmap.GetPixelsAsync()).ToArray();
        using var stream = new InMemoryRandomAccessStream();
        var encoder = await BitmapEncoder.CreateAsync(BitmapEncoder.PngEncoderId, stream);
        encoder.SetPixelData(
            BitmapPixelFormat.Bgra8, BitmapAlphaMode.Premultiplied,
            (uint)bitmap.PixelWidth, (uint)bitmap.PixelHeight, 96, 96, pixels);
        await encoder.FlushAsync();

        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        stream.Seek(0);
        await using var file = File.Create(path);
        await stream.AsStreamForRead().CopyToAsync(file);
    }
}
