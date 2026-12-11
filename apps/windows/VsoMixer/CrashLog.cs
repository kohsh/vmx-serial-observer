// Writes unhandled exceptions where they can be found afterwards.

namespace Vso.Mixer;

/// <summary>Appends unhandled exceptions to <c>%TEMP%\VsoMixer-crash.log</c>
/// (a WinExe has no console to print them to).</summary>
internal static class CrashLog
{
    /// <summary>The log file.</summary>
    public static string FilePath { get; } = Path.Combine(Path.GetTempPath(), "VsoMixer-crash.log");

    /// <summary>Appends <paramref name="exception"/> with a timestamp.</summary>
    public static void Write(Exception? exception)
    {
        if (exception is null)
        {
            return;
        }
        try
        {
            File.AppendAllText(FilePath, $"{DateTime.Now:O} {exception}{Environment.NewLine}{Environment.NewLine}");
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
}
