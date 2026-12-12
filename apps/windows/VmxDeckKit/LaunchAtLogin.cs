// Starts the app when the user signs in, through the per-user Run key.

using Microsoft.Win32;

namespace VmxDeck.Kit;

/// <summary>Launch at login through
/// <c>HKCU\Software\Microsoft\Windows\CurrentVersion\Run</c> (no admin
/// rights or packaging needed; Windows 10 and 11 alike). Tests point it at
/// another key.</summary>
public sealed class LaunchAtLogin(
    string keyPath = LaunchAtLogin.RunKey,
    string valueName = LaunchAtLogin.DefaultValueName)
{
    /// <summary>The per-user Run key.</summary>
    public const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";

    /// <summary>The value the app writes under it.</summary>
    public const string DefaultValueName = "VMX Deck";

    /// <summary>The argument the app is started with at login, so it stays
    /// in the tray instead of opening its flyout.</summary>
    public const string StartupArgument = "--startup";

    /// <summary>True if the Run key starts the app.</summary>
    public bool IsEnabled
    {
        get
        {
            using var key = Registry.CurrentUser.OpenSubKey(keyPath);
            return key?.GetValue(valueName) is string command && command.Length > 0;
        }
    }

    /// <summary>The command line it runs, if any.</summary>
    public string? Command
    {
        get
        {
            using var key = Registry.CurrentUser.OpenSubKey(keyPath);
            return key?.GetValue(valueName) as string;
        }
    }

    /// <summary>Starts <paramref name="exePath"/> at login (or stops doing
    /// so). Returns false if the registry refused.</summary>
    public bool Set(bool enabled, string exePath)
    {
        try
        {
            using var key = Registry.CurrentUser.CreateSubKey(keyPath, writable: true);
            if (enabled)
            {
                key.SetValue(valueName, CommandFor(exePath), RegistryValueKind.String);
            }
            else
            {
                key.DeleteValue(valueName, throwOnMissingValue: false);
            }
            return true;
        }
        catch (Exception e) when (e is UnauthorizedAccessException or System.Security.SecurityException or IOException)
        {
            return false;
        }
    }

    /// <summary>The Run command for <paramref name="exePath"/>.</summary>
    public static string CommandFor(string exePath) => $"\"{exePath}\" {StartupArgument}";
}
