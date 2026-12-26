using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;

namespace SyncSonic.Windows;

public sealed class SavedEndpointSetting
{
    public bool Enabled { get; set; }
    public float Volume { get; set; } = 1.0f;
    public float DelayMs { get; set; }
    public bool Muted { get; set; }
    public bool MonoDownmix { get; set; }
    public byte EqPreset { get; set; }
}

public sealed class AppSettings
{
    public string RoomName { get; set; } = "SyncSonic Studio";
    public string Pin { get; set; } = "";
    public int CodecIndex { get; set; } = 1;
    public string SourceId { get; set; } = "";
    public int SourceMode { get; set; } = 0;
    public bool MinimizeToTray { get; set; } = false;
    public DateTime? LastUpdatePromptUtc { get; set; }
    public bool HasSelectedLanguages { get; set; }
    public List<string> PreferredLanguages { get; set; } = new() { "English", "Hindi" };
    public string ThemeMode { get; set; } = "Dark";
    public bool LiquidGlass { get; set; } = true;
    public bool BetterGlassPerf { get; set; }
    public bool ReduceDynamicBlur { get; set; }
    public bool ReduceAnimation { get; set; }
    public bool BlurUnfocusedLyrics { get; set; } = true;
    public Dictionary<string, SavedEndpointSetting> Endpoints { get; set; } = new();
}

public static class SettingsStore
{
    private static readonly string SettingsPath = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
        "SyncSonic",
        "settings.json");

    public static AppSettings Load()
    {
        try
        {
            if (File.Exists(SettingsPath))
            {
                var json = File.ReadAllText(SettingsPath);
                var parsed = JsonSerializer.Deserialize<AppSettings>(json);
                if (parsed != null) return parsed;
            }
        }
        catch
        {
        }
        return new AppSettings();
    }

    public static void Save(AppSettings settings)
    {
        try
        {
            var dir = Path.GetDirectoryName(SettingsPath)!;
            Directory.CreateDirectory(dir);
            var json = JsonSerializer.Serialize(settings, new JsonSerializerOptions { WriteIndented = true });
            File.WriteAllText(SettingsPath, json);
        }
        catch
        {
        }
    }
}
