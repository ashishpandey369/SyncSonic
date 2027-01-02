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
    public string FontStyle { get; set; } = "Default";
    public bool ReduceAnimation { get; set; }
    public bool ReduceDynamicBlur { get; set; }
    public bool DisableBlendEffects { get; set; }
    public bool LiquidGlass { get; set; } = true;
    public bool BetterGlassPerf { get; set; }
    public bool ProgressiveBlur { get; set; } = true;
    public bool FullScreenCoverArt { get; set; } = true;
    public bool CoverArt43 { get; set; }
    public bool FullScreenAlbumCover { get; set; }
    public bool ShowTotalDuration { get; set; }
    public string PlayerTheme { get; set; } = "Default";
    public bool AnimatedCoverArt { get; set; } = true;
    public bool DisableArtistLoopingVideo { get; set; }
    public bool AnimatedCoverCellular { get; set; }
    public bool ArtistSignatures { get; set; }
    public bool HideLyricsPreview { get; set; }
    public bool BlurUnfocusedLyrics { get; set; } = true;
    public string LyricsSources { get; set; } = "LRCLIB (Synced)";
    public string TranslationLanguage { get; set; } = "Follows app language";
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
                if (parsed != null)
                {
                    // Guard against explicit JSON nulls overwriting defaults
                    parsed.RoomName ??= "SyncSonic Studio";
                    parsed.Pin ??= "";
                    parsed.SourceId ??= "";
                    parsed.ThemeMode ??= "Dark";
                    parsed.FontStyle ??= "Default";
                    parsed.PlayerTheme ??= "Default";
                    parsed.LyricsSources ??= "LRCLIB (Synced)";
                    parsed.TranslationLanguage ??= "Follows app language";
                    parsed.PreferredLanguages ??= new List<string> { "English", "Hindi" };
                    parsed.Endpoints ??= new Dictionary<string, SavedEndpointSetting>();
                    return parsed;
                }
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
            var tmpPath = SettingsPath + ".tmp";
            File.WriteAllText(tmpPath, json);
            File.Move(tmpPath, SettingsPath, overwrite: true);
        }
        catch
        {
        }
    }
}
