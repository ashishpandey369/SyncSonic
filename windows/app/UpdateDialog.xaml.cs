using System;
using System.Threading;
using System.Windows;

namespace SyncSonic.Windows;

public partial class UpdateDialog : Window
{
    private readonly UpdateReleaseInfo _info;
    private readonly Action _onLaunchingInstaller;
    private CancellationTokenSource? _downloadCts;
    private bool _closedByUser;

    public UpdateDialog(UpdateReleaseInfo info, Action onLaunchingInstaller)
    {
        InitializeComponent();
        _info = info;
        _onLaunchingInstaller = onLaunchingInstaller;
        TitleTxt.Text = $"Update Available ({info.TagName})";
        SubtitleTxt.Text = $"Installed: v{UpdateChecker.CurrentVersion.ToString(3)}  →  Latest: {info.TagName}";
        Closing += (_, _) =>
        {
            _closedByUser = true;
            _downloadCts?.Cancel();
        };
    }

    private void LaterBtn_Click(object sender, RoutedEventArgs e)
    {
        Close();
    }

    private async void UpdateBtn_Click(object sender, RoutedEventArgs e)
    {
        UpdateBtn.IsEnabled = false;
        LaterBtn.IsEnabled = false;
        DownloadBar.Visibility = Visibility.Visible;
        StatusTxt.Text = $"Downloading {_info.FileName}...";
        _downloadCts?.Cancel();
        _downloadCts?.Dispose();
        _downloadCts = new CancellationTokenSource();
        var ct = _downloadCts.Token;

        try
        {
            var progress = new Progress<double>(pct =>
            {
                if (_closedByUser) return;
                DownloadBar.Value = pct;
                StatusTxt.Text = $"Downloading {_info.FileName}... {pct:F0}%";
            });
            bool launched = await UpdateChecker.DownloadAndRunInstallerAsync(_info, progress, ct);
            if (_closedByUser || ct.IsCancellationRequested) return;
            if (launched)
            {
                StatusTxt.Text = "Restarting SyncSonic to install update...";
                DownloadBar.Value = 100;
                _closedByUser = false;
                Close();
                _onLaunchingInstaller();
                return;
            }
            Close();
        }
        catch (OperationCanceledException)
        {
            // Dialog closed or cancelled by user; do not terminate app.
        }
        catch (Exception ex)
        {
            if (_closedByUser) return;
            StatusTxt.Text = $"Download failed: {ex.Message}";
            UpdateBtn.IsEnabled = true;
            LaterBtn.IsEnabled = true;
        }
        finally
        {
            _downloadCts?.Dispose();
            _downloadCts = null;
        }
    }
}
