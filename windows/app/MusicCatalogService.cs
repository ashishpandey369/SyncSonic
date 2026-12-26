using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

namespace SyncSonic.Windows;

public enum MediaItemKind
{
    Track,
    Radio,
    LocalFile
}

public sealed class MusicTrackItem
{
    public string Id { get; init; } = "";
    public string Title { get; init; } = "";
    public string Artist { get; init; } = "";
    public string Genre { get; init; } = "";
    public string Mood { get; init; } = "";
    public string Language { get; init; } = "";
    public string ArtworkUrl { get; init; } = "";
    public string StreamUrl { get; init; } = "";
    public string LocalPath { get; init; } = "";
    public int DurationSec { get; init; }
    public bool IsDownloadable { get; init; }
    public bool IsRadio => Kind == MediaItemKind.Radio;
    public MediaItemKind Kind { get; init; } = MediaItemKind.Track;
    public string Subtitle => IsRadio ? $"{Genre} • Live Radio" : $"{Artist} • {Genre}";
    public string DurationDisplay => IsRadio ? "LIVE" : TimeSpan.FromSeconds(Math.Max(0, DurationSec)).ToString(@"m\:ss");
}

public sealed class LyricLine
{
    public long TimeMs { get; init; }
    public string Text { get; init; } = "";
}

public static class MusicCatalogService
{
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(12) };
    private static string _audiusHost = "https://api.audius.co";

    public static readonly IReadOnlyList<string> SupportedLanguages = new[]
    {
        "English", "Hindi", "Punjabi", "Spanish", "Tamil", "Telugu",
        "Korean", "Japanese", "Arabic", "French", "Portuguese", "Bhojpuri",
        "Haryanvi", "German", "Italian", "Lo-Fi / Instrumental"
    };

    public static readonly IReadOnlyList<string> MoodCategories = new[]
    {
        "All", "Relax", "Romance", "Feel good", "Party", "Podcasts", "Workout"
    };

    public static string DownloadsFolder
    {
        get
        {
            var dir = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.MyMusic),
                "SyncSonic Downloads");
            Directory.CreateDirectory(dir);
            return dir;
        }
    }

    static MusicCatalogService()
    {
        Http.DefaultRequestHeaders.UserAgent.ParseAdd("SyncSonic-Player/1.3.0");
    }

    private static async Task EnsureAudiusHostAsync()
    {
        try
        {
            var json = await Http.GetStringAsync("https://api.audius.co");
            using var doc = JsonDocument.Parse(json);
            if (doc.RootElement.TryGetProperty("data", out var arr) && arr.GetArrayLength() > 0)
            {
                var first = arr[0].GetString();
                if (!string.IsNullOrWhiteSpace(first)) _audiusHost = first;
            }
        }
        catch
        {
        }
    }

    public static async Task<List<MusicTrackItem>> FetchTrendingAsync(IEnumerable<string> languages, string mood = "All")
    {
        await EnsureAudiusHostAsync();
        var langList = languages.Where(l => !string.IsNullOrWhiteSpace(l)).ToList();
        var results = new List<MusicTrackItem>();

        try
        {
            // Fetch general trending + language/mood flavored tracks
            var tasks = new List<Task<List<MusicTrackItem>>>();
            if (!string.Equals(mood, "All", StringComparison.OrdinalIgnoreCase))
            {
                var moodQuery = mood switch
                {
                    "Relax" => "chill lofi relax",
                    "Romance" => "love romantic acoustic",
                    "Feel good" => "happy upbeat pop",
                    "Party" => "party dance club",
                    "Podcasts" => "podcast talk mix",
                    "Workout" => "gym workout trap",
                    _ => mood
                };
                tasks.Add(SearchAudiusAsync(moodQuery, 20));
            }
            else
            {
                tasks.Add(GetAudiusEndpointAsync($"{_audiusHost}/v1/tracks/trending?limit=20&app_name=SyncSonic"));
            }

            foreach (var lang in langList.Take(3))
            {
                if (!lang.StartsWith("Lo-Fi", StringComparison.OrdinalIgnoreCase))
                {
                    tasks.Add(SearchAudiusAsync(lang, 10));
                }
            }

            var batches = await Task.WhenAll(tasks);
            var seen = new HashSet<string>();
            foreach (var batch in batches)
            {
                foreach (var t in batch)
                {
                    if (seen.Add(t.Id)) results.Add(t);
                }
            }
        }
        catch
        {
        }
        return results;
    }

    public static Task<List<MusicTrackItem>> SearchAudiusAsync(string query, int limit = 25)
    {
        var q = Uri.EscapeDataString(query.Trim());
        return GetAudiusEndpointAsync($"{_audiusHost}/v1/tracks/search?query={q}&limit={limit}&app_name=SyncSonic");
    }

    private static async Task<List<MusicTrackItem>> GetAudiusEndpointAsync(string url)
    {
        var list = new List<MusicTrackItem>();
        try
        {
            var json = await Http.GetStringAsync(url);
            using var doc = JsonDocument.Parse(json);
            if (!doc.RootElement.TryGetProperty("data", out var data) || data.ValueKind != JsonValueKind.Array)
                return list;

            foreach (var el in data.EnumerateArray())
            {
                var id = el.TryGetProperty("id", out var idP) ? (idP.GetString() ?? "") : "";
                var title = el.TryGetProperty("title", out var tP) ? (tP.GetString() ?? "") : "";
                if (string.IsNullOrEmpty(id) || string.IsNullOrEmpty(title)) continue;

                string artist = "Unknown Artist";
                if (el.TryGetProperty("user", out var uP) && uP.TryGetProperty("name", out var nP))
                    artist = nP.GetString() ?? artist;

                string genre = el.TryGetProperty("genre", out var gP) ? (gP.GetString() ?? "Music") : "Music";
                string mood = el.TryGetProperty("mood", out var mP) ? (mP.GetString() ?? "") : "";
                int dur = el.TryGetProperty("duration", out var dP) && dP.ValueKind == JsonValueKind.Number ? dP.GetInt32() : 0;
                bool dl = el.TryGetProperty("is_downloadable", out var dlP) && dlP.ValueKind == JsonValueKind.True;

                string art = "";
                if (el.TryGetProperty("artwork", out var aP) && aP.ValueKind == JsonValueKind.Object)
                {
                    if (aP.TryGetProperty("480x480", out var a480)) art = a480.GetString() ?? "";
                    else if (aP.TryGetProperty("150x150", out var a150)) art = a150.GetString() ?? "";
                }

                list.Add(new MusicTrackItem
                {
                    Id = id,
                    Title = title,
                    Artist = artist,
                    Genre = genre,
                    Mood = mood,
                    ArtworkUrl = art,
                    StreamUrl = $"{_audiusHost}/v1/tracks/{id}/stream?app_name=SyncSonic",
                    DurationSec = dur,
                    IsDownloadable = dl,
                    Kind = MediaItemKind.Track
                });
            }
        }
        catch
        {
        }
        return list;
    }

    // Browse/Search all 40,000+ Radio-Browser channels directly inside the app (paginated by offset & limit)
    public static async Task<List<MusicTrackItem>> FetchRadioStationsAsync(
        string query = "",
        string languageFilter = "",
        int offset = 0,
        int limit = 80)
    {
        var list = new List<MusicTrackItem>();
        try
        {
            string url;
            if (!string.IsNullOrWhiteSpace(query))
            {
                var q = Uri.EscapeDataString(query.Trim());
                url = $"https://de1.api.radio-browser.info/json/stations/search?name={q}&hidebroken=true&order=votes&reverse=true&offset={offset}&limit={limit}";
            }
            else if (!string.IsNullOrWhiteSpace(languageFilter))
            {
                var lang = Uri.EscapeDataString(languageFilter.Trim().ToLowerInvariant());
                url = $"https://de1.api.radio-browser.info/json/stations/bylanguage/{lang}?hidebroken=true&order=votes&reverse=true&offset={offset}&limit={limit}";
            }
            else
            {
                url = $"https://de1.api.radio-browser.info/json/stations/topvote?hidebroken=true&offset={offset}&limit={limit}";
            }

            var json = await Http.GetStringAsync(url);
            using var doc = JsonDocument.Parse(json);
            if (doc.RootElement.ValueKind != JsonValueKind.Array) return list;

            foreach (var el in doc.RootElement.EnumerateArray())
            {
                var uuid = el.TryGetProperty("stationuuid", out var uP) ? (uP.GetString() ?? "") : "";
                var name = el.TryGetProperty("name", out var nP) ? (nP.GetString()?.Trim() ?? "") : "";
                var streamUrl = el.TryGetProperty("url_resolved", out var rP) ? (rP.GetString() ?? "") : "";
                if (string.IsNullOrEmpty(streamUrl) && el.TryGetProperty("url", out var urlP))
                    streamUrl = urlP.GetString() ?? "";
                if (string.IsNullOrEmpty(name) || string.IsNullOrEmpty(streamUrl)) continue;

                var tags = el.TryGetProperty("tags", out var tgP) ? (tgP.GetString() ?? "") : "";
                var country = el.TryGetProperty("countrycode", out var cP) ? (cP.GetString() ?? "") : "";
                var lang = el.TryGetProperty("language", out var lP) ? (lP.GetString() ?? "") : "";
                var favicon = el.TryGetProperty("favicon", out var fP) ? (fP.GetString() ?? "") : "";
                var codec = el.TryGetProperty("codec", out var coP) ? (coP.GetString() ?? "") : "";
                int bitrate = el.TryGetProperty("bitrate", out var bP) && bP.ValueKind == JsonValueKind.Number ? bP.GetInt32() : 0;

                var tagShort = string.Join(", ", tags.Split(',', StringSplitOptions.RemoveEmptyEntries).Take(2));
                var genreStr = string.IsNullOrEmpty(tagShort) ? $"{codec} {bitrate}k" : $"{tagShort} • {country}";

                list.Add(new MusicTrackItem
                {
                    Id = "radio_" + uuid,
                    Title = name,
                    Artist = string.IsNullOrEmpty(lang) ? country : lang,
                    Genre = genreStr,
                    Language = lang,
                    ArtworkUrl = favicon,
                    StreamUrl = streamUrl,
                    Kind = MediaItemKind.Radio
                });
            }
        }
        catch
        {
        }
        return list;
    }

    public static async Task<List<LyricLine>> FetchSyncedLyricsAsync(string title, string artist)
    {
        var lines = new List<LyricLine>();
        try
        {
            var q = Uri.EscapeDataString($"{title} {artist}".Trim());
            var json = await Http.GetStringAsync($"https://lrclib.net/api/search?q={q}");
            using var doc = JsonDocument.Parse(json);
            if (doc.RootElement.ValueKind != JsonValueKind.Array) return lines;

            foreach (var el in doc.RootElement.EnumerateArray())
            {
                if (!el.TryGetProperty("syncedLyrics", out var sP) || sP.ValueKind != JsonValueKind.String) continue;
                var lrc = sP.GetString();
                if (string.IsNullOrWhiteSpace(lrc)) continue;

                foreach (var rawLine in lrc.Split('\n'))
                {
                    var trimmed = rawLine.Trim();
                    if (!trimmed.StartsWith('[') || !trimmed.Contains(']')) continue;
                    int endBracket = trimmed.IndexOf(']');
                    var ts = trimmed.Substring(1, endBracket - 1);
                    var text = trimmed[(endBracket + 1)..].Trim();
                    var parts = ts.Split(':');
                    if (parts.Length == 2 &&
                        int.TryParse(parts[0], out int min) &&
                        double.TryParse(parts[1], System.Globalization.NumberStyles.Float,
                            System.Globalization.CultureInfo.InvariantCulture, out double sec))
                    {
                        lines.Add(new LyricLine
                        {
                            TimeMs = (long)((min * 60.0 + sec) * 1000.0),
                            Text = string.IsNullOrEmpty(text) ? "♪" : text
                        });
                    }
                }
                if (lines.Count > 0) break;
            }
        }
        catch
        {
        }
        return lines;
    }

    public static async Task<string?> DownloadTrackAsync(
        MusicTrackItem item,
        IProgress<double>? progress = null,
        CancellationToken ct = default)
    {
        if (string.IsNullOrEmpty(item.StreamUrl) || item.IsRadio) return null;
        var safeName = string.Concat($"{item.Artist} - {item.Title}".Split(Path.GetInvalidFileNameChars())).Trim();
        if (string.IsNullOrEmpty(safeName)) safeName = item.Id;
        var destPath = Path.Combine(DownloadsFolder, safeName + ".mp3");

        using var resp = await Http.GetAsync(item.StreamUrl, HttpCompletionOption.ResponseHeadersRead, ct);
        resp.EnsureSuccessStatusCode();
        var total = resp.Content.Headers.ContentLength ?? -1L;

        await using var src = await resp.Content.ReadAsStreamAsync(ct);
        await using var dst = File.Create(destPath);
        var buf = new byte[65536];
        long done = 0;
        int read;
        while ((read = await src.ReadAsync(buf, ct)) > 0)
        {
            await dst.WriteAsync(buf.AsMemory(0, read), ct);
            done += read;
            if (total > 0) progress?.Report((double)done / total * 100.0);
        }
        return destPath;
    }

    public static List<MusicTrackItem> ScanLocalLibrary()
    {
        var items = new List<MusicTrackItem>();
        var exts = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { ".mp3", ".m4a", ".wav", ".flac", ".aac", ".ogg" };
        var dirs = new[]
        {
            DownloadsFolder,
            Environment.GetFolderPath(Environment.SpecialFolder.MyMusic)
        }.Distinct(StringComparer.OrdinalIgnoreCase);

        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var dir in dirs)
        {
            if (!Directory.Exists(dir)) continue;
            try
            {
                foreach (var file in Directory.EnumerateFiles(dir, "*.*", SearchOption.AllDirectories).Take(200))
                {
                    if (!exts.Contains(Path.GetExtension(file)) || !seen.Add(file)) continue;
                    var isDl = file.StartsWith(DownloadsFolder, StringComparison.OrdinalIgnoreCase);
                    items.Add(new MusicTrackItem
                    {
                        Id = "local_" + file.GetHashCode(),
                        Title = Path.GetFileNameWithoutExtension(file),
                        Artist = isDl ? "Downloaded" : "Local Music",
                        Genre = Path.GetExtension(file).TrimStart('.').ToUpperInvariant(),
                        LocalPath = file,
                        StreamUrl = file,
                        Kind = MediaItemKind.LocalFile
                    });
                }
            }
            catch
            {
            }
        }
        return items;
    }
}
