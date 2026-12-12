// App icons for the session rows: the icon file Windows reports, else the
// icon of the process's executable.

using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;

namespace VmxDeck.Mixer;

internal static class SessionIcons
{
    private const int IconSize = 32;
    private static readonly Dictionary<string, ImageSource?> s_cache = [];

    /// <summary>The icon for a session, or null to show the generic glyph.
    /// Call on the UI thread; results are cached.</summary>
    public static async Task<ImageSource?> LoadAsync(string iconPath, uint processId)
    {
        var key = iconPath + "|" + processId;
        if (s_cache.TryGetValue(key, out var cached))
        {
            return cached;
        }
        var png = await Task.Run(() => PngFor(iconPath, processId));
        ImageSource? source = null;
        if (png is not null)
        {
            var bitmap = new BitmapImage();
            using var stream = new MemoryStream(png);
            await bitmap.SetSourceAsync(stream.AsRandomAccessStream());
            source = bitmap;
        }
        s_cache[key] = source;
        return source;
    }

    // Windows reports icons as "C:\path\app.exe,-101" or "@%SystemRoot%\...":
    // take the file and index when it has them, else ask the executable.
    private static byte[]? PngFor(string iconPath, uint processId)
    {
        try
        {
            using var icon = FromIconPath(iconPath) ?? FromProcess(processId);
            if (icon is null)
            {
                return null;
            }
            using var bitmap = icon.ToBitmap();
            using var stream = new MemoryStream();
            bitmap.Save(stream, ImageFormat.Png);
            return stream.ToArray();
        }
        catch (Exception e) when (e is ArgumentException or IOException or System.ComponentModel.Win32Exception or InvalidOperationException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    private static Icon? FromIconPath(string iconPath)
    {
        if (string.IsNullOrWhiteSpace(iconPath))
        {
            return null;
        }
        var path = Environment.ExpandEnvironmentVariables(iconPath.TrimStart('@'));
        var index = 0;
        var comma = path.LastIndexOf(',');
        if (comma > 0 && int.TryParse(path[(comma + 1)..], out var parsed))
        {
            index = parsed;
            path = path[..comma];
        }
        if (!File.Exists(path))
        {
            return null;
        }
        return Icon.ExtractIcon(path, index, IconSize);
    }

    private static Icon? FromProcess(uint processId)
    {
        if (processId == 0)
        {
            return null;
        }
        using var process = Process.GetProcessById((int)processId);
        var exe = process.MainModule?.FileName;
        return exe is null ? null : Icon.ExtractIcon(exe, 0, IconSize) ?? Icon.ExtractAssociatedIcon(exe);
    }
}
