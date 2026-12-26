using System;
using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Reflection;
using System.Text.Json;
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
        Assembly.GetExecutingAssembly().GetName().Version ?? new Version(1, 3, 1, 0);

    public static async Task<UpdateReleaseInfo?> CheckForUpdateAsync()
    {
        try
        {
            using var resp = await Http.GetAsync(LatestReleaseApi);
            if (!resp.IsSuccessStatusCode) return null;

            var json = await resp.Content.ReadAsStringAsync();
            using var doc = JsonDocument.Parse(json);
            var root = doc.RootElement;

            var tag = root.TryGetProperty("tag_name", out var tProp) ? (tProp.GetString() ?? "") : "";
            var cleanVer = tag.TrimStart('v', 'V').Split('-')[0];
            if (!Version.TryParse(cleanVer, out var remoteVer)) return null;

            var cur = new Version(CurrentVersion.Major, CurrentVersion.Minor, Math.Max(0, CurrentVersion.Build));
            var rem = new Version(remoteVer.Major, remoteVer.Minor, Math.Max(0, remoteVer.Build));
            if (rem <= cur) return null;

            string dlUrl = "";
            string fileName = "SyncSonic-Setup.exe";
            if (root.TryGetProperty("assets", out var assets) && assets.ValueKind == JsonValueKind.Array)
            {
                foreach (var a in assets.EnumerateArray())
                {
                    var name = a.TryGetProperty("name", out var nProp) ? (nProp.GetString() ?? "") : "";
                    var url = a.TryGetProperty("browser_download_url", out var uProp) ? (uProp.GetString() ?? "") : "";
                    if (name.Equals("SyncSonic-Setup.exe", StringComparison.OrdinalIgnoreCase))
                    {
                        dlUrl = url;
                        fileName = name;
                        break;
                    }
                    if (string.IsNullOrEmpty(dlUrl) && name.EndsWith(".exe", StringComparison.OrdinalIgnoreCase))
                    {
                        dlUrl = url;
                        fileName = name;
                    }
                }
            }

            if (string.IsNullOrEmpty(dlUrl))
            {
                dlUrl = "https://github.com/ashishpandey369/SyncSonic/releases/latest";
            }

            var notes = root.TryGetProperty("body", out var bProp) ? (bProp.GetString() ?? "") : "";
            return new UpdateReleaseInfo
            {
                TagName = tag,
                VersionText = cleanVer,
                DownloadUrl = dlUrl,
                FileName = fileName,
                ReleaseNotes = notes
            };
        }
        catch
        {
            return null;
        }
    }

    public static async Task<bool> DownloadAndRunInstallerAsync(UpdateReleaseInfo info, IProgress<double>? progress = null)
    {
        if (!info.DownloadUrl.EndsWith(".exe", StringComparison.OrdinalIgnoreCase))
        {
            Process.Start(new ProcessStartInfo(info.DownloadUrl) { UseShellExecute = true });
            return false;
        }

        var tempPath = Path.Combine(Path.GetTempPath(), info.FileName);
        using var dlHttp = new HttpClient { Timeout = TimeSpan.FromMinutes(5) };
        dlHttp.DefaultRequestHeaders.UserAgent.ParseAdd($"SyncSonic-Updater/{CurrentVersion.ToString(3)}");

        using var resp = await dlHttp.GetAsync(info.DownloadUrl, HttpCompletionOption.ResponseHeadersRead);
        resp.EnsureSuccessStatusCode();

        var total = resp.Content.Headers.ContentLength ?? -1L;
        await using (var src = await resp.Content.ReadAsStreamAsync())
        await using (var dst = File.Create(tempPath))
        {
            var buf = new byte[65536];
            long readTotal = 0;
            int read;
            while ((read = await src.ReadAsync(buf)) > 0)
            {
                await dst.WriteAsync(buf.AsMemory(0, read));
                readTotal += read;
                if (total > 0)
                {
                    progress?.Report((double)readTotal / total * 100.0);
                }
            }
        }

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
