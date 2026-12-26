using System;
using System.Windows;

namespace SyncSonic.Windows;

public partial class UpdateDialog : Window
{
    private readonly UpdateReleaseInfo _info;
    private readonly Action _onLaunchingInstaller;

    public UpdateDialog(UpdateReleaseInfo info, Action onLaunchingInstaller)
    {
        InitializeComponent();
        _info = info;
        _onLaunchingInstaller = onLaunchingInstaller;
        TitleTxt.Text = $"Update Available ({info.TagName})";
        SubtitleTxt.Text = $"Installed: v{UpdateChecker.CurrentVersion.ToString(3)}  →  Latest: {info.TagName}";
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

        try
        {
            var progress = new Progress<double>(pct =>
            {
                DownloadBar.Value = pct;
                StatusTxt.Text = $"Downloading {_info.FileName}... {pct:F0}%";
            });
            bool launched = await UpdateChecker.DownloadAndRunInstallerAsync(_info, progress);
            if (launched)
            {
                StatusTxt.Text = "Restarting SyncSonic to install update...";
                DownloadBar.Value = 100;
                Close();
                _onLaunchingInstaller();
                return;
            }
            Close();
        }
        catch (Exception ex)
        {
            StatusTxt.Text = $"Download failed: {ex.Message}";
            UpdateBtn.IsEnabled = true;
            LaterBtn.IsEnabled = true;
        }
    }
}
