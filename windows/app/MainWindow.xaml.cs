using System;
using System.Collections.ObjectModel;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using WinForms = System.Windows.Forms;
using Color = System.Windows.Media.Color;

namespace SyncSonic.Windows;

public partial class MainWindow : Window
{
    private readonly IntPtr _engine;
    private readonly DispatcherTimer _uiTimer;
    private readonly DispatcherTimer _saveTimer;
    private readonly AppSettings _settings;
    private WinForms.NotifyIcon? _trayIcon;
    private UpdateReleaseInfo? _availableUpdate;
    private bool _suppressEvents;
    private bool _reallyExiting;

    public ObservableCollection<EndpointViewModel> Endpoints { get; } = new();
    public ObservableCollection<NetworkClientViewModel> NetworkClients { get; } = new();
    public ObservableCollection<SourceDeviceOption> SourceOptions { get; } = new();

    public MainWindow()
    {
        InitializeComponent();
        Width = Math.Min(980, SystemParameters.WorkArea.Width * 0.92);
        Height = Math.Min(640, SystemParameters.WorkArea.Height * 0.90);

        _engine = NativeBridge.ss_create();
        _settings = SettingsStore.Load();

        EndpointsList.ItemsSource = Endpoints;
        NetworkClientsList.ItemsSource = NetworkClients;
        SourceCombo.ItemsSource = SourceOptions;

        RoomNameBox.Text = _settings.RoomName;
        PinBox.Text = _settings.Pin;
        CodecCombo.SelectedIndex = Math.Clamp(_settings.CodecIndex, 0, 1);

        SetupTrayIcon();
        RefreshDevices();
        RefreshLocalIps();

        _uiTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(80) };
        _uiTimer.Tick += UiTimer_Tick;
        _uiTimer.Start();

        _saveTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(450) };
        _saveTimer.Tick += (_, _) =>
        {
            _saveTimer.Stop();
            SaveCurrentSettings();
        };

        Loaded += async (_, _) => await CheckForUpdatesOnStartupAsync();

        Closing += (_, e) =>
        {
            if (!_reallyExiting && _settings.MinimizeToTray && _trayIcon != null)
            {
                e.Cancel = true;
                Hide();
                _trayIcon.ShowBalloonTip(1500, "SyncSonic", "Running in background tray. Double-click icon to reopen.", WinForms.ToolTipIcon.Info);
                return;
            }
            SaveCurrentSettings();
            _uiTimer.Stop();
            _trayIcon?.Dispose();
            NativeBridge.ss_destroy(_engine);
        };
    }

    private async Task CheckForUpdatesOnStartupAsync()
    {
        var curVer = UpdateChecker.CurrentVersion.ToString(3);
        VersionBadgeTxt.Text = $"v{curVer} • Checking...";

        _availableUpdate = await UpdateChecker.CheckForUpdateAsync();
        if (_availableUpdate != null)
        {
            VersionBadgeBtn.Background = new SolidColorBrush(Color.FromRgb(0x3B, 0x23, 0x08));
            VersionBadgeBtn.BorderBrush = new SolidColorBrush(Color.FromRgb(0xD2, 0x99, 0x22));
            VersionDot.Fill = new SolidColorBrush(Color.FromRgb(0xF0, 0x88, 0x3E));
            VersionBadgeTxt.Foreground = new SolidColorBrush(Color.FromRgb(0xF0, 0x88, 0x3E));
            VersionBadgeTxt.Text = $"Update Available ({_availableUpdate.TagName})";

            var lastPrompt = _settings.LastUpdatePromptUtc;
            bool weekElapsed = !lastPrompt.HasValue || (DateTime.UtcNow - lastPrompt.Value) >= TimeSpan.FromDays(7);
            if (weekElapsed && IsVisible)
            {
                _settings.LastUpdatePromptUtc = DateTime.UtcNow;
                SettingsStore.Save(_settings);
                ShowUpdateDialog(_availableUpdate);
            }
        }
        else
        {
            VersionBadgeBtn.Background = new SolidColorBrush(Color.FromRgb(0x16, 0x38, 0x26));
            VersionBadgeBtn.BorderBrush = new SolidColorBrush(Color.FromRgb(0x2E, 0xA0, 0x43));
            VersionDot.Fill = new SolidColorBrush(Color.FromRgb(0x3F, 0xB9, 0x50));
            VersionBadgeTxt.Foreground = new SolidColorBrush(Color.FromRgb(0x3F, 0xB9, 0x50));
            VersionBadgeTxt.Text = $"v{curVer} • Latest";
        }
    }

    private void ShowUpdateDialog(UpdateReleaseInfo info)
    {
        var dlg = new UpdateDialog(info, () =>
        {
            _reallyExiting = true;
            SaveCurrentSettings();
            _uiTimer.Stop();
            _trayIcon?.Dispose();
            NativeBridge.ss_destroy(_engine);
            System.Windows.Application.Current.Shutdown();
        })
        {
            Owner = this
        };
        dlg.ShowDialog();
    }

    private async void VersionBadgeBtn_Click(object sender, RoutedEventArgs e)
    {
        if (_availableUpdate != null)
        {
            ShowUpdateDialog(_availableUpdate);
            return;
        }
        VersionBadgeBtn.IsEnabled = false;
        await CheckForUpdatesOnStartupAsync();
        VersionBadgeBtn.IsEnabled = true;
    }

    private void SetupTrayIcon()
    {
        try
        {
            var exePath = Environment.ProcessPath;
            var icon = (!string.IsNullOrEmpty(exePath) && File.Exists(exePath))
                ? System.Drawing.Icon.ExtractAssociatedIcon(exePath)
                : null;

            var menu = new WinForms.ContextMenuStrip();
            menu.Items.Add("Open SyncSonic", null, (_, _) => RestoreFromTray());
            menu.Items.Add("Start / Stop Streaming", null, (_, _) => Dispatcher.Invoke(() => StartStopBtn_Click(this, new RoutedEventArgs())));
            menu.Items.Add(new WinForms.ToolStripSeparator());
            menu.Items.Add("Exit SyncSonic", null, (_, _) =>
            {
                _reallyExiting = true;
                Dispatcher.Invoke(Close);
            });

            _trayIcon = new WinForms.NotifyIcon
            {
                Icon = icon ?? System.Drawing.SystemIcons.Application,
                Text = "SyncSonic — One Source. Every Ear.",
                Visible = true,
                ContextMenuStrip = menu
            };
            _trayIcon.DoubleClick += (_, _) => Dispatcher.Invoke(RestoreFromTray);
        }
        catch
        {
        }
    }

    private void RestoreFromTray()
    {
        Show();
        WindowState = WindowState.Normal;
        Activate();
    }

    private void SaveCurrentSettings()
    {
        _settings.RoomName = RoomNameBox.Text.Trim();
        _settings.Pin = PinBox.Text.Trim();
        _settings.CodecIndex = CodecCombo.SelectedIndex;
        if (SourceCombo.SelectedItem is SourceDeviceOption opt)
        {
            _settings.SourceId = opt.Id;
            _settings.SourceMode = opt.SourceMode;
        }
        foreach (var ep in Endpoints)
        {
            _settings.Endpoints[ep.Id] = new SavedEndpointSetting
            {
                Enabled = ep.Enabled,
                Volume = ep.Volume,
                DelayMs = ep.DelayMs,
                Muted = ep.Muted,
                MonoDownmix = ep.MonoDownmix,
                EqPreset = (byte)ep.EqPreset
            };
        }
        SettingsStore.Save(_settings);
    }

    private void RefreshLocalIps()
    {
        var sb = new StringBuilder(256);
        NativeBridge.ss_get_local_ips(_engine, sb, sb.Capacity);
        LocalIpTxt.Text = sb.Length > 0 ? sb.ToString() : "127.0.0.1";
    }

    private void RefreshDevices()
    {
        _suppressEvents = true;
        try
        {
            var devArr = new SSDeviceInfo[32];
            int count = NativeBridge.ss_list_devices(_engine, 0, devArr, devArr.Length);

            var existingMap = Endpoints.ToDictionary(e => e.Id, e => e);
            Endpoints.Clear();
            SourceOptions.Clear();

            SourceOptions.Add(new SourceDeviceOption
            {
                Id = "",
                DisplayName = "Windows System Audio (Default Output Loopback)",
                SourceMode = 0
            });

            for (int i = 0; i < count; i++)
            {
                var d = devArr[i];
                if (existingMap.TryGetValue(d.id, out var existing))
                {
                    Endpoints.Add(existing);
                }
                else
                {
                    var vm = new EndpointViewModel
                    {
                        Id = d.id,
                        Name = d.name,
                        IsBluetooth = d.is_bluetooth != 0,
                        IsDefault = d.is_default != 0
                    };
                    if (_settings.Endpoints.TryGetValue(d.id, out var saved))
                    {
                        vm.Enabled = saved.Enabled;
                        vm.Volume = saved.Volume;
                        vm.DelayMs = saved.DelayMs;
                        vm.Muted = saved.Muted;
                        vm.MonoDownmix = saved.MonoDownmix;
                        vm.EqPreset = (EqPresetOption)saved.EqPreset;
                        var p = vm.ToNativeProfile();
                        NativeBridge.ss_update_listener_profile(_engine, vm.Id, ref p);
                        NativeBridge.ss_set_output_enabled(_engine, vm.Id, vm.Enabled ? 1 : 0);
                    }
                    Endpoints.Add(vm);
                }

                SourceOptions.Add(new SourceDeviceOption
                {
                    Id = d.id,
                    DisplayName = $"Loopback: {d.name}",
                    SourceMode = 0
                });
            }

            SourceOptions.Add(new SourceDeviceOption
            {
                Id = "__TEST_TONE__",
                DisplayName = "Built-in Stereo Test Tone (440Hz / 554Hz)",
                SourceMode = 1
            });

            var matchIdx = SourceOptions.ToList().FindIndex(s => s.Id == _settings.SourceId && s.SourceMode == _settings.SourceMode);
            SourceCombo.SelectedIndex = matchIdx >= 0 ? matchIdx : 0;
            if (SourceCombo.SelectedItem is SourceDeviceOption sel)
            {
                NativeBridge.ss_set_source(_engine, sel.SourceMode, sel.SourceMode == 1 ? "" : sel.Id);
            }
            OutputCountTxt.Text = $"{Endpoints.Count} audio endpoint(s)";
        }
        finally
        {
            _suppressEvents = false;
        }
    }

    private void UiTimer_Tick(object? sender, EventArgs e)
    {
        if (_engine == IntPtr.Zero) return;

        if (NativeBridge.ss_poll_devices_changed(_engine) != 0)
        {
            RefreshDevices();
            RefreshLocalIps();
        }

        CapturePeakBar.Value = Math.Clamp(NativeBridge.ss_get_capture_peak(_engine) * 100.0, 0.0, 100.0);

        var statsArr = new SSEndpointStats[32];
        int n = NativeBridge.ss_get_output_stats(_engine, statsArr, statsArr.Length);
        for (int i = 0; i < n; i++)
        {
            var st = statsArr[i];
            var vm = Endpoints.FirstOrDefault(x => x.Id == st.id);
            if (vm != null)
            {
                vm.Connected = st.connected != 0;
                vm.IsSourcePassthrough = st.is_source_passthrough != 0;
                vm.PeakLevel = st.peak_level;
            }
        }

        if (NativeBridge.ss_is_network_host_running(_engine) != 0)
        {
            var clientsArr = new SSNetworkClient[32];
            int cn = NativeBridge.ss_get_network_clients(_engine, clientsArr, clientsArr.Length);
            NetworkClients.Clear();
            for (int i = 0; i < cn; i++)
            {
                NetworkClients.Add(new NetworkClientViewModel
                {
                    SessionId = clientsArr[i].session_id,
                    Name = clientsArr[i].name,
                    IpAddress = clientsArr[i].ip_address,
                    Port = clientsArr[i].port,
                    PacketsSent = clientsArr[i].packets_sent
                });
            }
            NetClientsHeader.Text = $"Connected Android Listeners ({cn})";
        }
    }

    private void SourceCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressEvents || SourceCombo.SelectedItem is not SourceDeviceOption opt) return;
        NativeBridge.ss_set_source(_engine, opt.SourceMode, opt.SourceMode == 1 ? "" : opt.Id);
        SaveCurrentSettings();
    }

    private void StartStopBtn_Click(object sender, RoutedEventArgs e)
    {
        bool running = NativeBridge.ss_is_engine_running(_engine) != 0;
        if (!running)
        {
            if (NativeBridge.ss_start_engine(_engine) != 0)
            {
                StartStopBtn.Content = "Stop Streaming";
                StartStopBtn.Background = new SolidColorBrush(Color.FromRgb(0xDA, 0x36, 0x33));
                StatusPillTxt.Text = "STREAMING LIVE";
                StatusPillTxt.Foreground = new SolidColorBrush(Color.FromRgb(0x3F, 0xB9, 0x50));
            }
        }
        else
        {
            NativeBridge.ss_stop_engine(_engine);
            StartStopBtn.Content = "Start Streaming";
            StartStopBtn.Background = new SolidColorBrush(Color.FromRgb(0x23, 0x86, 0x36));
            StatusPillTxt.Text = "READY";
            StatusPillTxt.Foreground = new SolidColorBrush(Color.FromRgb(0x8B, 0x94, 0x9E));
        }
    }

    private void RefreshBtn_Click(object sender, RoutedEventArgs e)
    {
        RefreshDevices();
        RefreshLocalIps();
    }

    private void CopyIpBtn_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            System.Windows.Clipboard.SetText(LocalIpTxt.Text);
            CopyIpBtn.Content = "Copied!";
            Task.Delay(1500).ContinueWith(_ => Dispatcher.Invoke(() => CopyIpBtn.Content = "Copy IP"));
        }
        catch
        {
        }
    }

    private void GuideBtn_Click(object sender, RoutedEventArgs e)
    {
        System.Windows.MessageBox.Show(
            "How SyncSonic Streams Audio to Every Ear:\n\n" +
            "1. PC Multi-Bluetooth Mode:\n" +
            "   • Pair 2–3 Bluetooth headphones directly to Windows.\n" +
            "   • Check the boxes next to each earphone, then click 'Start Streaming'.\n" +
            "   • Use 'Auto-Align All Delays' so different earbuds play in exact sync.\n\n" +
            "2. Android & Wi-Fi Mesh Mode:\n" +
            "   • Click 'Start Wi-Fi Room' on the right panel.\n" +
            "   • Connect Android phones to the same Wi-Fi or PC/Phone Hotspot.\n" +
            "   • Open SyncSonic on Android — your PC room appears automatically (UDP 47200/47201).\n\n" +
            "3. Tray Mode:\n" +
            "   • Closing the window minimizes SyncSonic to the system tray. Right-click the tray icon to Exit.",
            "SyncSonic Connectivity Guide",
            MessageBoxButton.OK,
            MessageBoxImage.Information);
    }

    private void WhisperBtn_Click(object sender, RoutedEventArgs e)
    {
        bool active = WhisperBtn.Content?.ToString()?.Contains("ON") == true;
        bool next = !active;
        NativeBridge.ss_set_whisper_mic(_engine, next ? 1 : 0, "");
        WhisperBtn.Content = next ? "Whisper Mic: ON (Ducking)" : "Whisper Mic: OFF";
        WhisperBtn.Background = new SolidColorBrush(next
            ? Color.FromRgb(0x89, 0x57, 0xE5)
            : Color.FromRgb(0x21, 0x26, 0x2D));
    }

    private void ScheduleSettingsSave()
    {
        _saveTimer.Stop();
        _saveTimer.Start();
    }

    private void EndpointToggle_Changed(object sender, RoutedEventArgs e)
    {
        if (_suppressEvents || sender is not System.Windows.Controls.CheckBox cb || cb.Tag is not EndpointViewModel vm) return;
        var profile = vm.ToNativeProfile();
        NativeBridge.ss_update_listener_profile(_engine, vm.Id, ref profile);
        NativeBridge.ss_set_output_enabled(_engine, vm.Id, vm.Enabled ? 1 : 0);
        ScheduleSettingsSave();
    }

    private void ProfileControl_Changed(object sender, RoutedEventArgs e)
    {
        if (_suppressEvents || sender is not FrameworkElement fe || fe.Tag is not EndpointViewModel vm) return;
        var profile = vm.ToNativeProfile();
        NativeBridge.ss_update_listener_profile(_engine, vm.Id, ref profile);
        ScheduleSettingsSave();
    }

    private void EqCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressEvents || sender is not System.Windows.Controls.ComboBox cb || cb.Tag is not EndpointViewModel vm) return;
        var profile = vm.ToNativeProfile();
        NativeBridge.ss_update_listener_profile(_engine, vm.Id, ref profile);
        ScheduleSettingsSave();
    }

    private async void CalibrateEndpoint_Click(object sender, RoutedEventArgs e)
    {
        if (sender is not System.Windows.Controls.Button btn || btn.Tag is not EndpointViewModel vm) return;
        btn.IsEnabled = false;
        vm.CalibrationNote = "Playing chirp & listening...";
        var res = await Task.Run(() =>
        {
            NativeBridge.ss_calibrate_endpoint(_engine, vm.Id, out var r);
            return r;
        });
        vm.CalibrationNote = res.message;
        btn.IsEnabled = true;
    }

    private async void AutoAlignAllBtn_Click(object sender, RoutedEventArgs e)
    {
        AutoAlignAllBtn.IsEnabled = false;
        AutoAlignAllBtn.Content = "Calibrating...";
        int aligned = await Task.Run(() => NativeBridge.ss_auto_align_all(_engine));

        var statsArr = new SSEndpointStats[32];
        int n = NativeBridge.ss_get_output_stats(_engine, statsArr, statsArr.Length);
        _suppressEvents = true;
        try
        {
            for (int i = 0; i < n; i++)
            {
                var vm = Endpoints.FirstOrDefault(x => x.Id == statsArr[i].id);
                if (vm != null)
                {
                    vm.DelayMs = statsArr[i].profile.delay_ms;
                    if (vm.Enabled) vm.CalibrationNote = $"Aligned (+{Math.Round(vm.DelayMs)} ms)";
                }
            }
        }
        finally
        {
            _suppressEvents = false;
        }
        SaveCurrentSettings();

        AutoAlignAllBtn.Content = $"Auto-Align All Delays ({aligned} OK)";
        AutoAlignAllBtn.IsEnabled = true;
    }

    private void NetworkHostBtn_Click(object sender, RoutedEventArgs e)
    {
        bool running = NativeBridge.ss_is_network_host_running(_engine) != 0;
        if (!running)
        {
            int codec = CodecCombo.SelectedIndex == 0 ? 0 : 1;
            if (NativeBridge.ss_start_network_host(_engine, RoomNameBox.Text.Trim(), PinBox.Text.Trim(), codec) != 0)
            {
                NetworkHostBtn.Content = "Stop Wi-Fi Room";
                NetworkHostBtn.Background = new SolidColorBrush(Color.FromRgb(0xDA, 0x36, 0x33));
                SaveCurrentSettings();
            }
        }
        else
        {
            NativeBridge.ss_stop_network_host(_engine);
            NetworkClients.Clear();
            NetClientsHeader.Text = "Connected Android Listeners (0)";
            NetworkHostBtn.Content = "Start Wi-Fi Room";
            NetworkHostBtn.Background = new SolidColorBrush(Color.FromRgb(0x1F, 0x6F, 0xEB));
        }
    }
}
