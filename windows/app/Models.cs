using System;
using System.ComponentModel;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Windows.Data;
using System.Windows.Media.Imaging;

namespace SyncSonic.Windows;

public sealed class ArtworkUrlConverter : IValueConverter
{
    private static readonly BitmapImage FallbackLogo = new(new Uri("pack://application:,,,/Assets/logo.png"));

    public object Convert(object? value, Type targetType, object? parameter, CultureInfo culture)
    {
        if (value is string url && url.StartsWith("http", StringComparison.OrdinalIgnoreCase))
        {
            try
            {
                var bmp = new BitmapImage();
                bmp.BeginInit();
                bmp.UriSource = new Uri(url, UriKind.Absolute);
                bmp.DecodePixelWidth = 140;
                bmp.CacheOption = BitmapCacheOption.OnLoad;
                bmp.EndInit();
                return bmp;
            }
            catch
            {
            }
        }
        return FallbackLogo;
    }

    public object ConvertBack(object? value, Type targetType, object? parameter, CultureInfo culture)
        => System.Windows.Data.Binding.DoNothing;
}

public sealed class LanguageTileViewModel : INotifyPropertyChanged
{
    private bool _selected;
    public string Name { get; init; } = "";
    public bool Selected
    {
        get => _selected;
        set { if (_selected != value) { _selected = value; PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Selected))); } }
    }
    public event PropertyChangedEventHandler? PropertyChanged;
}

public enum EqPresetOption : byte
{
    Flat = 0,
    BassBoost = 1,
    VocalClarity = 2,
    TrebleBoost = 3,
    Cinema = 4,
    Custom = 5
}

public sealed class EndpointViewModel : INotifyPropertyChanged
{
    private bool _enabled;
    private bool _connected = true;
    private bool _isSourcePassthrough;
    private float _peakLevel;
    private float _volume = 1.0f;
    private float _delayMs;
    private bool _muted;
    private bool _monoDownmix;
    private EqPresetOption _eqPreset = EqPresetOption.Flat;
    private string _calibrationNote = "";

    public string Id { get; init; } = "";
    public string Name { get; init; } = "";
    public bool IsBluetooth { get; init; }
    public bool IsDefault { get; init; }

    public string BadgeText => IsBluetooth ? "BLUETOOTH" : (IsDefault ? "DEFAULT" : "WIRED / USB");

    public bool Enabled
    {
        get => _enabled;
        set { if (_enabled != value) { _enabled = value; OnPropertyChanged(); } }
    }

    public bool Connected
    {
        get => _connected;
        set { if (_connected != value) { _connected = value; OnPropertyChanged(); OnPropertyChanged(nameof(StatusLabel)); } }
    }

    public bool IsSourcePassthrough
    {
        get => _isSourcePassthrough;
        set { if (_isSourcePassthrough != value) { _isSourcePassthrough = value; OnPropertyChanged(); OnPropertyChanged(nameof(StatusLabel)); } }
    }

    public string StatusLabel => !Enabled ? "Idle" : (!Connected ? "Disconnected" : (IsSourcePassthrough ? "Direct Source" : "Streaming"));

    public float PeakLevel
    {
        get => _peakLevel;
        set { _peakLevel = value; OnPropertyChanged(); OnPropertyChanged(nameof(PeakPercent)); }
    }

    public double PeakPercent => Math.Clamp(_peakLevel * 100.0, 0.0, 100.0);

    public float Volume
    {
        get => _volume;
        set { _volume = Math.Clamp(value, 0.0f, 2.0f); OnPropertyChanged(); OnPropertyChanged(nameof(VolumeLabel)); }
    }

    public string VolumeLabel => $"{Math.Round(Volume * 100)}%";

    public float DelayMs
    {
        get => _delayMs;
        set { _delayMs = Math.Clamp(value, 0.0f, 500.0f); OnPropertyChanged(); OnPropertyChanged(nameof(DelayLabel)); }
    }

    public string DelayLabel => $"{Math.Round(DelayMs)} ms";

    public bool Muted
    {
        get => _muted;
        set { if (_muted != value) { _muted = value; OnPropertyChanged(); } }
    }

    public bool MonoDownmix
    {
        get => _monoDownmix;
        set { if (_monoDownmix != value) { _monoDownmix = value; OnPropertyChanged(); } }
    }

    public EqPresetOption EqPreset
    {
        get => _eqPreset;
        set
        {
            if (_eqPreset != value)
            {
                _eqPreset = value;
                OnPropertyChanged();
                OnPropertyChanged(nameof(EqPresetIndex));
            }
        }
    }

    public int EqPresetIndex
    {
        get => Math.Clamp((int)_eqPreset, 0, 4);
        set => EqPreset = (EqPresetOption)Math.Clamp(value, 0, 4);
    }

    public string CalibrationNote
    {
        get => _calibrationNote;
        set { _calibrationNote = value; OnPropertyChanged(); }
    }

    public SSListenerProfile ToNativeProfile() => new()
    {
        volume = Volume,
        delay_ms = DelayMs,
        muted = Muted ? 1 : 0,
        mono_downmix = MonoDownmix ? 1 : 0,
        eq_preset = (byte)EqPreset,
        bass_db = 0,
        mid_db = 0,
        treble_db = 0
    };

    public event PropertyChangedEventHandler? PropertyChanged;
    private void OnPropertyChanged([CallerMemberName] string? name = null)
        => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}

public sealed class NetworkClientViewModel
{
    public uint SessionId { get; init; }
    public string Name { get; init; } = "";
    public string IpAddress { get; init; } = "";
    public ushort Port { get; init; }
    public ulong PacketsSent { get; init; }
    public string EndpointDisplay => $"{IpAddress}:{Port}  ({PacketsSent} pkts)";
}

public sealed class SourceDeviceOption
{
    public string Id { get; init; } = "";
    public string DisplayName { get; init; } = "";
    public int SourceMode { get; init; } // 0 = Loopback, 1 = TestTone
}
