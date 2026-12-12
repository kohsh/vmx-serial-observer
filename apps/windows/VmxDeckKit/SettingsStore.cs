// Keeps the app's HostSettings in a JSON file.

using System.Text.Json;

namespace VmxDeck.Kit;

/// <summary>The app's stored settings, in a JSON file (by default
/// <c>%LOCALAPPDATA%\VMX Deck\settings.json</c>). Every change is saved at
/// once.</summary>
public sealed class SettingsStore
{
    private static readonly JsonSerializerOptions s_json = new() { WriteIndented = true };

    private HostSettings _settings;

    /// <summary>The default file.</summary>
    public static string DefaultPath { get; } = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "VMX Deck",
        "settings.json");

    /// <summary>Loads the settings in <paramref name="path"/>; defaults if
    /// the file is missing or unreadable.</summary>
    public SettingsStore(string? path = null)
    {
        FilePath = path ?? DefaultPath;
        _settings = Load(FilePath);
    }

    /// <summary>Where the settings live.</summary>
    public string FilePath { get; }

    /// <summary>The settings; setting a different value saves it.</summary>
    public HostSettings Settings
    {
        get => _settings;
        set
        {
            if (value == _settings)
            {
                return;
            }
            _settings = value;
            Save();
        }
    }

    private static HostSettings Load(string path)
    {
        try
        {
            return JsonSerializer.Deserialize<HostSettings>(File.ReadAllText(path), s_json) ?? new HostSettings();
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException)
        {
            return new HostSettings();
        }
    }

    private void Save()
    {
        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(FilePath)!);
            // Write then rename, so a crash never leaves half a file.
            var temp = FilePath + ".tmp";
            File.WriteAllText(temp, JsonSerializer.Serialize(_settings, s_json));
            File.Move(temp, FilePath, overwrite: true);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // The settings still apply for this run; there is nobody to tell.
        }
    }
}
