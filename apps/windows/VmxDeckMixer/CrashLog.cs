// Writes unhandled exceptions where they can be found afterwards.

namespace VmxDeck.Mixer;

/// <summary>Appends unhandled exceptions to <c>%TEMP%\VmxDeckMixer-crash.log</c>
/// (a WinExe has no console to print them to).</summary>
internal static class CrashLog
{
    /// <summary>The log file.</summary>
    public static string FilePath { get; } = Path.Combine(Path.GetTempPath(), "VmxDeckMixer-crash.log");

    /// <summary>Appends <paramref name="exception"/> with a timestamp.</summary>
    public static void Write(Exception? exception)
    {
        if (exception is null)
        {
            return;
        }
        try
        {
            File.AppendAllText(FilePath, $"{DateTime.Now:O} {Describe(exception)}{Environment.NewLine}{Environment.NewLine}");
        }
        catch (IOException)
        {
            // Nowhere else to report it.
        }
    }

    /// <summary>Appends a line with a timestamp.</summary>
    public static void WriteLine(string message)
    {
        try
        {
            File.AppendAllText(FilePath, $"{DateTime.Now:O} {message}{Environment.NewLine}");
        }
        catch (IOException)
        {
            // Nowhere else to report it.
        }
    }

    /// <summary><paramref name="exception"/> with its data: WinRT errors
    /// keep their detailed message (for XAML, the line and position) in
    /// <see cref="Exception.Data"/>, under "RestrictedDescription".</summary>
    public static string Describe(Exception exception)
    {
        var text = new System.Text.StringBuilder(exception.ToString());
        for (var e = exception; e is not null; e = e.InnerException)
        {
            foreach (System.Collections.DictionaryEntry entry in e.Data)
            {
                text.Append(Environment.NewLine).Append("  ").Append(entry.Key).Append(": ").Append(entry.Value);
            }
        }
        return text.ToString();
    }
}
