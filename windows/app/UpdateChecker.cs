using System;
using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Reflection;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

namespace SyncSonic.Windows;

public sealed class UpdateReleaseInfo
{
    public string TagName { get; init; } = "";
    public string VersionText { get; init; } = "";
    public string DownloadUrl { get; init; } = "";
    public string FileName { get; init; } = "SyncSonic-Setup.exe";
    public string ReleaseNotes { get; init; } = "";
}

public static class UpdateChecker
{
    private const string LatestReleaseApi = "https://api.github.com/repos/ashishpandey369/SyncSonic/releases/latest";

    private static readonly HttpClient Http = new()
    {
        Timeout = TimeSpan.FromSeconds(8)
    };

    static UpdateChecker()
    {
        Http.DefaultRequestHeaders.UserAgent.ParseAdd($"SyncSonic-Windows/{CurrentVersion.ToString(3)}");
    }

    public static Version CurrentVersion =>
        Assembly.GetExecutingAssembly().GetName().Version ?? new Version(1, 4, 1, 0);

    public static bool IsAllowedHttpsUrl(string url, out Uri? parsed)
    {
        parsed = null;
        if (!Uri.TryCreate(url, UriKind.Absolute, out var uri)) return false;
        if (!string.Equals(uri.Scheme, Uri.UriSchemeHttps, StringComparison.OrdinalIgnoreCase)) return false;
        var host = uri.Host.ToLowerInvariant();
        if (host != "github.com" && host != "api.github.com" && host != "objects.githubusercontent.com" &&
            !host.EndsWith(".githubusercontent.com", StringComparison.Ordinal))
        {
            return false;
        }
        parsed = uri;
        return true;
    }

    public static string SanitizeAssetFileName(string rawName)
    {
        var leaf = Path.GetFileName(rawName ?? "");
        foreach (var ch in Path.GetInvalidFileNameChars())
        {
            leaf = leaf.Replace(ch, '_');
        }
        leaf = leaf.Trim().TrimEnd('.');
        if (string.IsNullOrWhiteSpace(leaf) || !leaf.EndsWith(".exe", StringComparison.OrdinalIgnoreCase))
        {
            return "SyncSonic-Setup.exe";
        }
        return leaf;
    }

    public static async Task<(UpdateReleaseInfo? Release, bool CheckFailed)> CheckForUpdateWithStatusAsync()
    {
        try
        {
            using var resp = await Http.GetAsync(LatestReleaseApi);
            if (!resp.IsSuccessStatusCode) return (null, true);

            var json = await resp.Content.ReadAsStringAsync();
            using var doc = JsonDocument.Parse(json);
            var root = doc.RootElement;

            var tag = root.TryGetProperty("tag_name", out var tProp) ? (tProp.GetString() ?? "") : "";
            var rawClean = tag.TrimStart('v', 'V');
            if (rawClean.Contains('-')) return (null, false); // skip pre-release tags
            if (!Version.TryParse(rawClean, out var remoteVer)) return (null, false);

            var cur = new Version(CurrentVersion.Major, CurrentVersion.Minor, Math.Max(0, CurrentVersion.Build));
            var rem = new Version(remoteVer.Major, remoteVer.Minor, Math.Max(0, remoteVer.Build));
            if (rem <= cur) return (null, false);

            string dlUrl = "";
            string fileName = "SyncSonic-Setup.exe";
            if (root.TryGetProperty("assets", out var assets) && assets.ValueKind == JsonValueKind.Array)
            {
                foreach (var a in assets.EnumerateArray())
                {
                    var name = a.TryGetProperty("name", out var nProp) ? (nProp.GetString() ?? "") : "";
                    var url = a.TryGetProperty("browser_download_url", out var uProp) ? (uProp.GetString() ?? "") : "";
                    if (!IsAllowedHttpsUrl(url, out _)) continue;
                    if (name.Equals("SyncSonic-Setup.exe", StringComparison.OrdinalIgnoreCase))
                    {
                        dlUrl = url;
                        fileName = SanitizeAssetFileName(name);
                        break;
                    }
                    if (string.IsNullOrEmpty(dlUrl) && name.EndsWith(".exe", StringComparison.OrdinalIgnoreCase))
                    {
                        dlUrl = url;
                        fileName = SanitizeAssetFileName(name);
                    }
                }
            }

            if (string.IsNullOrEmpty(dlUrl))
            {
                dlUrl = "https://github.com/ashishpandey369/SyncSonic/releases/latest";
            }

            var notes = root.TryGetProperty("body", out var bProp) ? (bProp.GetString() ?? "") : "";
            return (new UpdateReleaseInfo
            {
                TagName = tag,
                VersionText = rawClean,
                DownloadUrl = dlUrl,
                FileName = fileName,
                ReleaseNotes = notes
            }, false);
        }
        catch
        {
            return (null, true);
        }
    }

    public static async Task<UpdateReleaseInfo?> CheckForUpdateAsync()
    {
        var (release, _) = await CheckForUpdateWithStatusAsync();
        return release;
    }

    public static async Task<bool> DownloadAndRunInstallerAsync(
        UpdateReleaseInfo info,
        IProgress<double>? progress = null,
        CancellationToken ct = default)
    {
        if (!IsAllowedHttpsUrl(info.DownloadUrl, out var dlUri) || dlUri == null)
        {
            throw new InvalidOperationException("Untrusted or invalid update URL.");
        }

        if (!dlUri.AbsolutePath.EndsWith(".exe", StringComparison.OrdinalIgnoreCase))
        {
            Process.Start(new ProcessStartInfo(dlUri.AbsoluteUri) { UseShellExecute = true });
            return false;
        }

        var safeFileName = SanitizeAssetFileName(info.FileName);
        var tempPath = Path.Combine(Path.GetTempPath(), safeFileName);
        var partPath = tempPath + ".part";
        using var dlHttp = new HttpClient { Timeout = TimeSpan.FromMinutes(5) };
        dlHttp.DefaultRequestHeaders.UserAgent.ParseAdd($"SyncSonic-Updater/{CurrentVersion.ToString(3)}");

        try
        {
            using var resp = await dlHttp.GetAsync(dlUri, HttpCompletionOption.ResponseHeadersRead, ct);
            resp.EnsureSuccessStatusCode();

            var total = resp.Content.Headers.ContentLength ?? -1L;
            await using (var src = await resp.Content.ReadAsStreamAsync(ct))
            await using (var dst = File.Create(partPath))
            {
                var buf = new byte[65536];
                long readTotal = 0;
                int read;
                while ((read = await src.ReadAsync(buf, ct)) > 0)
                {
                    await dst.WriteAsync(buf.AsMemory(0, read), ct);
                    readTotal += read;
                    if (total > 0)
                    {
                        progress?.Report((double)readTotal / total * 100.0);
                    }
                }
            }
            ct.ThrowIfCancellationRequested();
            File.Move(partPath, tempPath, overwrite: true);
        }
        catch
        {
            try { if (File.Exists(partPath)) File.Delete(partPath); } catch { }
            throw;
        }

        ct.ThrowIfCancellationRequested();

        // Wait briefly for this SyncSonic process to exit cleanly, ensure no stray tray instance remains,
        // then launch Inno Setup with /SILENT /SUPPRESSMSGBOXES so it updates with a clean progress bar
        // and auto-relaunches SyncSonic via [Run] postinstall.
        int currentPid = Environment.ProcessId;
        var escapedPath = tempPath.Replace("'", "''");
        var psScript =
            $"Wait-Process -Id {currentPid} -Timeout 5 -ErrorAction SilentlyContinue; " +
            "Get-Process -Name 'SyncSonic' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue; " +
            "Start-Sleep -Milliseconds 500; " +
            $"Start-Process -FilePath '{escapedPath}' -ArgumentList '/SILENT','/SUPPRESSMSGBOXES','/CLOSEAPPLICATIONS','/NORESTART'";

        Process.Start(new ProcessStartInfo
        {
            FileName = "powershell.exe",
            Arguments = $"-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -Command \"{psScript}\"",
            UseShellExecute = true,
            WindowStyle = ProcessWindowStyle.Hidden
        });
        return true;
    }
}
