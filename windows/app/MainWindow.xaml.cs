using System;
using System.Collections.ObjectModel;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;

namespace SyncSonic.Windows;

public partial class MainWindow : Window
{
    private readonly IntPtr _engine;
    private readonly DispatcherTimer _uiTimer;
    private bool _suppressEvents;

    public ObservableCollection<EndpointViewModel> Endpoints { get; } = new();
    public ObservableCollection<NetworkClientViewModel> NetworkClients { get; } = new();
    public ObservableCollection<SourceDeviceOption> SourceOptions { get; } = new();

    public MainWindow()
    {
        InitializeComponent();
        _engine = NativeBridge.ss_create();

        EndpointsList.ItemsSource = Endpoints;
        NetworkClientsList.ItemsSource = NetworkClients;
        SourceCombo.ItemsSource = SourceOptions;

        RefreshDevices();
        RefreshLocalIps();

        _uiTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(80) };
        _uiTimer.Tick += UiTimer_Tick;
        _uiTimer.Start();

        Closed += (_, _) =>
        {
            _uiTimer.Stop();
            NativeBridge.ss_destroy(_engine);
        };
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
                    Endpoints.Add(new EndpointViewModel
                    {
                        Id = d.id,
                        Name = d.name,
                        IsBluetooth = d.is_bluetooth != 0,
                        IsDefault = d.is_default != 0
                    });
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

            if (SourceCombo.SelectedIndex < 0 && SourceOptions.Count > 0)
            {
                SourceCombo.SelectedIndex = 0;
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
            }
        }
        else
        {
            NativeBridge.ss_stop_engine(_engine);
            StartStopBtn.Content = "Start Streaming";
            StartStopBtn.Background = new SolidColorBrush(Color.FromRgb(0x23, 0x86, 0x36));
        }
    }

    private void RefreshBtn_Click(object sender, RoutedEventArgs e)
    {
        RefreshDevices();
        RefreshLocalIps();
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

    private void EndpointToggle_Changed(object sender, RoutedEventArgs e)
    {
        if (_suppressEvents || sender is not CheckBox cb || cb.Tag is not EndpointViewModel vm) return;
        var profile = vm.ToNativeProfile();
        NativeBridge.ss_update_listener_profile(_engine, vm.Id, ref profile);
        NativeBridge.ss_set_output_enabled(_engine, vm.Id, vm.Enabled ? 1 : 0);
    }

    private void ProfileControl_Changed(object sender, RoutedEventArgs e)
    {
        if (_suppressEvents || sender is not FrameworkElement fe || fe.Tag is not EndpointViewModel vm) return;
        var profile = vm.ToNativeProfile();
        NativeBridge.ss_update_listener_profile(_engine, vm.Id, ref profile);
    }

    private void EqCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressEvents || sender is not ComboBox cb || cb.Tag is not EndpointViewModel vm) return;
        var profile = vm.ToNativeProfile();
        NativeBridge.ss_update_listener_profile(_engine, vm.Id, ref profile);
    }

    private async void CalibrateEndpoint_Click(object sender, RoutedEventArgs e)
    {
        if (sender is not Button btn || btn.Tag is not EndpointViewModel vm) return;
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

        // Pull updated delay values back to UI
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
