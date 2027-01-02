using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Effects;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using WinForms = System.Windows.Forms;
using Color = System.Windows.Media.Color;
using Brushes = System.Windows.Media.Brushes;

namespace SyncSonic.Windows;

public partial class MainWindow : Window
{
    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

    private IntPtr _engine;
    private readonly object _engineLock = new();
    private volatile bool _shuttingDown;
    private int _inFlightCalibrations;
    private readonly DispatcherTimer _uiTimer;
    private readonly DispatcherTimer _saveTimer;
    private readonly AppSettings _settings;
    private WinForms.NotifyIcon? _trayIcon;
    private UpdateReleaseInfo? _availableUpdate;
    private bool _suppressEvents;
    private bool _reallyExiting;
    private bool _eofHandledForTrack;
    private bool _radioLoading;
    private int _homeGen;
    private int _radioGen;
    private int _searchGen;
    private int _lyricsGen;
    private CancellationTokenSource? _radioDebounceCts;

    private string _selectedMood = "All";
    private int _radioOffset;
    private string _radioLangFilter = "";
    private MusicTrackItem? _currentTrack;
    private List<MusicTrackItem> _currentQueue = new();

    public ObservableCollection<EndpointViewModel> Endpoints { get; } = new();
    public ObservableCollection<NetworkClientViewModel> NetworkClients { get; } = new();
    public ObservableCollection<SourceDeviceOption> SourceOptions { get; } = new();

    public ObservableCollection<MusicTrackItem> TrendingTracks { get; } = new();
    public ObservableCollection<MusicTrackItem> TopPicksTracks { get; } = new();
    public ObservableCollection<MusicTrackItem> RadioStations { get; } = new();
    public ObservableCollection<MusicTrackItem> LibraryTracks { get; } = new();
    public ObservableCollection<MusicTrackItem> SearchTracks { get; } = new();
    public ObservableCollection<MusicTrackItem> SearchRadios { get; } = new();
    public ObservableCollection<LyricLine> SyncedLyrics { get; } = new();
    public ObservableCollection<LanguageTileViewModel> LanguageTiles { get; } = new();

    public MainWindow()
    {
        InitializeComponent();
        Width = Math.Min(1060, SystemParameters.WorkArea.Width * 0.92);
        Height = Math.Min(680, SystemParameters.WorkArea.Height * 0.90);

        _engine = NativeBridge.ss_create();
        if (_engine == IntPtr.Zero)
        {
            System.Windows.MessageBox.Show(
                "SyncSonic native audio engine failed to initialize.",
                "SyncSonic Startup Error", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        _settings = SettingsStore.Load();

        EndpointsList.ItemsSource = Endpoints;
        NetworkClientsList.ItemsSource = NetworkClients;
        SourceCombo.ItemsSource = SourceOptions;

        TopPicksList.ItemsSource = TopPicksTracks;
        TrendingList.ItemsSource = TrendingTracks;
        ExploreTracksList.ItemsSource = TrendingTracks;
        RadioStationsList.ItemsSource = RadioStations;
        LibraryTracksList.ItemsSource = LibraryTracks;
        SearchTracksList.ItemsSource = SearchTracks;
        SearchRadioList.ItemsSource = SearchRadios;
        LyricsList.ItemsSource = SyncedLyrics;
        LanguageTilesList.ItemsSource = LanguageTiles;

        RoomNameBox.Text = _settings.RoomName;
        PinBox.Text = _settings.Pin;
        CodecCombo.SelectedIndex = Math.Clamp(_settings.CodecIndex, 0, 1);

        _suppressEvents = true;
        ThemeModeCombo.SelectedIndex = _settings.ThemeMode switch { "System" => 0, "Light" => 1, _ => 2 };
        FontStyleCombo.SelectedIndex = _settings.FontStyle switch { "Clean Sans" => 1, "Rounded" => 2, "Monospace" => 3, _ => 0 };
        ReduceAnimCheck.IsChecked = _settings.ReduceAnimation;
        ReduceBlurCheck.IsChecked = _settings.ReduceDynamicBlur;
        DisableBlendCheck.IsChecked = _settings.DisableBlendEffects;
        GlassCheck.IsChecked = _settings.LiquidGlass;
        PerfGlassCheck.IsChecked = _settings.BetterGlassPerf;
        ProgressiveBlurCheck.IsChecked = _settings.ProgressiveBlur;
        FullScreenCoverCheck.IsChecked = _settings.FullScreenCoverArt;
        Cover43Check.IsChecked = _settings.CoverArt43;
        FullAlbumCoverCheck.IsChecked = _settings.FullScreenAlbumCover;
        ShowTotalDurCheck.IsChecked = _settings.ShowTotalDuration;
        PlayerThemeCombo.SelectedIndex = _settings.PlayerTheme switch { "Legacy" => 1, "Simple" => 2, _ => 0 };
        AnimatedCoverCheck.IsChecked = _settings.AnimatedCoverArt;
        DisableArtistVideoCheck.IsChecked = _settings.DisableArtistLoopingVideo;
        AnimatedCellularCheck.IsChecked = _settings.AnimatedCoverCellular;
        ArtistSignaturesCheck.IsChecked = _settings.ArtistSignatures;
        HideLyricsPreviewCheck.IsChecked = _settings.HideLyricsPreview;
        BlurLyricsCheck.IsChecked = _settings.BlurUnfocusedLyrics;
        LyricsSourcesCombo.SelectedIndex = _settings.LyricsSources.Contains("Embedded") ? 1 : 0;
        TranslationLangCombo.SelectedIndex = _settings.TranslationLanguage switch
        {
            "English" => 1, "Hindi" => 2, "Spanish" => 3, "French" => 4, "Japanese" => 5, "Korean" => 6, _ => 0
        };
        MinimizeToTrayCheck.IsChecked = _settings.MinimizeToTray;
        _suppressEvents = false;

        BuildMoodAndGenreChips();
        SetupTrayIcon();
        RefreshDevices();
        RefreshLocalIps();
        RefreshLibrary();
        UpdateLanguageLabels();

        if (!_settings.HasSelectedLanguages)
        {
            ShowLanguagePicker(allowCancel: false);
        }

        _uiTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(100) };
        _uiTimer.Tick += UiTimer_Tick;
        _uiTimer.Start();

        _saveTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(450) };
        _saveTimer.Tick += (_, _) =>
        {
            _saveTimer.Stop();
            SaveCurrentSettings();
        };

        Loaded += async (_, _) =>
        {
            EnableDarkWindowFrame();
            ApplyAppearanceEffects();
            Dispatcher.BeginInvoke(new Action(() => MoveNavGlassLens(0, animate: false)), DispatcherPriority.Loaded);
            await LoadHomeFeedAsync();
            await LoadRadioAsync(reset: true);
            await CheckForUpdatesOnStartupAsync();
        };

        Closing += (_, e) =>
        {
            if (!_reallyExiting && _settings.MinimizeToTray && _trayIcon != null)
            {
                e.Cancel = true;
                Hide();
                _trayIcon.ShowBalloonTip(1500, "SyncSonic", "Running in background tray. Double-click icon to reopen.", WinForms.ToolTipIcon.Info);
                return;
            }
            ShutdownCleanly();
        };
    }

    private void ShutdownCleanly()
    {
        if (_shuttingDown) return;
        _shuttingDown = true;
        _radioDebounceCts?.Cancel();
        SaveCurrentSettings();
        _uiTimer.Stop();
        _saveTimer.Stop();
        _trayIcon?.Dispose();
        _trayIcon = null;

        // Wait briefly for any in-flight native calibration call so ss_destroy cannot UAF.
        var deadline = DateTime.UtcNow.AddSeconds(3);
        while (Volatile.Read(ref _inFlightCalibrations) > 0 && DateTime.UtcNow < deadline)
        {
            Thread.Sleep(20);
        }
        IntPtr toDestroy;
        lock (_engineLock)
        {
            toDestroy = _engine;
            _engine = IntPtr.Zero;
        }
        if (toDestroy != IntPtr.Zero) NativeBridge.ss_destroy(toDestroy);
        App.ReleaseAppMutex();
        Environment.Exit(0);
    }

    private void BuildMoodAndGenreChips()
    {
        MoodChipsPanel.Children.Clear();
        foreach (var mood in MusicCatalogService.MoodCategories)
        {
            bool active = mood == _selectedMood;
            var btn = new System.Windows.Controls.Button
            {
                Content = mood,
                Style = (Style)FindResource("PillBtn"),
                Padding = new Thickness(12, 5, 12, 5),
                Margin = new Thickness(0, 0, 6, 0),
                Background = active ? Brushes.White : new SolidColorBrush(Color.FromArgb(0x28, 0xFF, 0xFF, 0xFF)),
                Foreground = active ? Brushes.Black : Brushes.White,
                BorderBrush = new SolidColorBrush(Color.FromArgb(0x33, 0xFF, 0xFF, 0xFF)),
                BorderThickness = new Thickness(1),
                Tag = mood
            };
            btn.Click += async (_, _) =>
            {
                _selectedMood = mood;
                BuildMoodAndGenreChips();
                await LoadHomeFeedAsync();
            };
            MoodChipsPanel.Children.Add(btn);
        }

        ExploreGenresPanel.Children.Clear();
        foreach (var g in _settings.PreferredLanguages.Concat(new[] { "Electronic", "Hip-Hop", "Lo-Fi", "Pop", "Acoustic", "Rock" }).Distinct())
        {
            var btn = new System.Windows.Controls.Button
            {
                Content = g,
                Style = (Style)FindResource("SecondaryBtn"),
                Padding = new Thickness(14, 8, 14, 8),
                Margin = new Thickness(0, 0, 8, 8)
            };
            btn.Click += async (_, _) =>
            {
                SwitchNavTab(4);
                GlobalSearchBox.Text = g;
                await RunGlobalSearchAsync(g);
            };
            ExploreGenresPanel.Children.Add(btn);
        }

        RadioLangChipsPanel.Children.Clear();
        foreach (var lang in _settings.PreferredLanguages)
        {
            bool sel = _radioLangFilter == lang;
            var btn = new System.Windows.Controls.Button
            {
                Content = lang,
                Style = (Style)FindResource("PillBtn"),
                Padding = new Thickness(10, 4, 10, 4),
                Margin = new Thickness(0, 0, 6, 4),
                Background = sel ? new SolidColorBrush(Color.FromRgb(0x1F, 0x6F, 0xEB)) : new SolidColorBrush(Color.FromArgb(0x22, 0xFF, 0xFF, 0xFF)),
                Foreground = Brushes.White,
                BorderBrush = new SolidColorBrush(Color.FromArgb(0x33, 0xFF, 0xFF, 0xFF)),
                BorderThickness = new Thickness(1)
            };
            btn.Click += async (_, _) =>
            {
                _radioLangFilter = (_radioLangFilter == lang) ? "" : lang;
                BuildMoodAndGenreChips();
                await LoadRadioAsync(reset: true);
            };
            RadioLangChipsPanel.Children.Add(btn);
        }
    }

    private void UpdateLanguageLabels()
    {
        ActiveLanguagesTxt.Text = string.Join(", ", _settings.PreferredLanguages);
        HomeLangBtn.Content = "Languages: " + string.Join(", ", _settings.PreferredLanguages.Take(2));
    }

    private void ShowLanguagePicker(bool allowCancel)
    {
        LanguageTiles.Clear();
        foreach (var lang in MusicCatalogService.SupportedLanguages)
        {
            LanguageTiles.Add(new LanguageTileViewModel
            {
                Name = lang,
                Selected = _settings.PreferredLanguages.Contains(lang, StringComparer.OrdinalIgnoreCase)
            });
        }
        LangCancelBtn.Visibility = allowCancel ? Visibility.Visible : Visibility.Collapsed;
        LanguagePickerOverlay.Visibility = Visibility.Visible;
    }

    private void LanguageTile_Click(object sender, MouseButtonEventArgs e)
    {
        if (sender is FrameworkElement fe && fe.Tag is LanguageTileViewModel tile)
        {
            tile.Selected = !tile.Selected;
        }
    }

    private void OpenLanguagePicker_Click(object sender, RoutedEventArgs e) => ShowLanguagePicker(allowCancel: true);
    private void LangCancelBtn_Click(object sender, RoutedEventArgs e) => LanguagePickerOverlay.Visibility = Visibility.Collapsed;

    private async void LangConfirmBtn_Click(object sender, RoutedEventArgs e)
    {
        var picked = LanguageTiles.Where(t => t.Selected).Select(t => t.Name).ToList();
        if (picked.Count == 0) picked.Add("English");

        _settings.HasSelectedLanguages = true;
        _settings.PreferredLanguages = picked;
        SaveCurrentSettings();
        UpdateLanguageLabels();
        BuildMoodAndGenreChips();
        LanguagePickerOverlay.Visibility = Visibility.Collapsed;

        await LoadHomeFeedAsync();
        await LoadRadioAsync(reset: true);
    }

    private async Task LoadHomeFeedAsync()
    {
        int gen = Interlocked.Increment(ref _homeGen);
        var list = await MusicCatalogService.FetchTrendingAsync(_settings.PreferredLanguages, _selectedMood);
        if (_shuttingDown || gen != Volatile.Read(ref _homeGen)) return;
        TrendingTracks.Clear();
        TopPicksTracks.Clear();
        foreach (var t in list) TrendingTracks.Add(t);
        foreach (var t in list.Take(8)) TopPicksTracks.Add(t);
    }

    private async Task LoadRadioAsync(bool reset)
    {
        if (!reset && _radioLoading) return;
        int gen = Interlocked.Increment(ref _radioGen);
        _radioLoading = true;
        int offset = reset ? 0 : _radioOffset;
        try
        {
            var batch = await MusicCatalogService.FetchRadioStationsAsync(RadioSearchBox.Text, _radioLangFilter, offset, 80);
            if (_shuttingDown || gen != Volatile.Read(ref _radioGen)) return;
            if (reset)
            {
                RadioStations.Clear();
                _radioOffset = 0;
            }
            foreach (var st in batch) RadioStations.Add(st);
            _radioOffset += batch.Count;
            LoadMoreRadioBtn.Content = $"Load More Radio Channels ({RadioStations.Count} loaded)";
        }
        finally
        {
            if (gen == Volatile.Read(ref _radioGen)) _radioLoading = false;
        }
    }

    private void RefreshLibrary()
    {
        LibraryFolderHint.Text = $"Folder: {MusicCatalogService.DownloadsFolder}";
        var items = MusicCatalogService.ScanLocalLibrary();
        LibraryTracks.Clear();
        foreach (var i in items) LibraryTracks.Add(i);
    }

    private void NavTab_Click(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement fe && int.TryParse(fe.Tag?.ToString(), out int tab))
        {
            SwitchNavTab(tab);
        }
    }

    private void SwitchNavTab(int tab)
    {
        HomeView.Visibility = tab == 0 ? Visibility.Visible : Visibility.Collapsed;
        ExploreView.Visibility = tab == 1 ? Visibility.Visible : Visibility.Collapsed;
        RadioView.Visibility = tab == 2 ? Visibility.Visible : Visibility.Collapsed;
        LibraryView.Visibility = tab == 3 ? Visibility.Visible : Visibility.Collapsed;
        SearchView.Visibility = tab == 4 ? Visibility.Visible : Visibility.Collapsed;
        SettingsMultiEarView.Visibility = tab == 5 ? Visibility.Visible : Visibility.Collapsed;
        SettingsView.Visibility = tab == 6 ? Visibility.Visible : Visibility.Collapsed;

        UIElement? activeView = tab switch
        {
            0 => HomeView,
            1 => ExploreView,
            2 => RadioView,
            3 => LibraryView,
            4 => SearchView,
            5 => SettingsMultiEarView,
            6 => SettingsView,
            _ => null
        };
        if (activeView != null && !_settings.ReduceAnimation)
        {
            var slide = new TranslateTransform(0, 14);
            activeView.RenderTransform = slide;
            activeView.Opacity = 0;
            activeView.BeginAnimation(OpacityProperty, new DoubleAnimation(0, 1, TimeSpan.FromMilliseconds(180)));
            slide.BeginAnimation(TranslateTransform.YProperty, new DoubleAnimation(14, 0, TimeSpan.FromMilliseconds(220))
            {
                EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut }
            });
        }
        else if (activeView != null)
        {
            activeView.Opacity = 1;
            activeView.RenderTransform = Transform.Identity;
        }

        var navBtns = new[] { NavHomeBtn, NavExploreBtn, NavRadioBtn, NavLibraryBtn, NavSearchBtn };
        for (int i = 0; i < navBtns.Length; i++)
        {
            bool active = i == tab;
            navBtns[i].Background = Brushes.Transparent;
            navBtns[i].Foreground = active ? Brushes.White : new SolidColorBrush(Color.FromRgb(0x94, 0xA3, 0xB8));
            navBtns[i].FontWeight = active ? FontWeights.Bold : FontWeights.Normal;
        }
        if (tab >= 0 && tab < navBtns.Length)
        {
            MoveNavGlassLens(tab, animate: !_settings.ReduceAnimation);
        }
    }

    private async void TrackTile_Click(object sender, MouseButtonEventArgs e)
    {
        if (sender is not FrameworkElement fe || fe.Tag is not MusicTrackItem item) return;
        await PlayMusicItemAsync(item);
    }

    private async Task PlayMusicItemAsync(MusicTrackItem item)
    {
        if (_shuttingDown || _engine == IntPtr.Zero) return;
        _currentTrack = item;
        _eofHandledForTrack = false;
        if (TrendingTracks.Contains(item)) _currentQueue = TrendingTracks.ToList();
        else if (RadioStations.Contains(item)) _currentQueue = RadioStations.ToList();
        else if (SearchRadios.Contains(item)) _currentQueue = SearchRadios.ToList();
        else if (LibraryTracks.Contains(item)) _currentQueue = LibraryTracks.ToList();
        else if (SearchTracks.Contains(item)) _currentQueue = SearchTracks.ToList();

        MiniTitleTxt.Text = item.Title;
        MiniArtistTxt.Text = item.IsRadio ? $"LIVE RADIO • {item.Genre}" : item.Artist;
        MiniPlayPauseBtn.Content = "Pause";

        if (item.ArtworkUrl.StartsWith("http", StringComparison.OrdinalIgnoreCase))
        {
            try { MiniArtImg.Source = new BitmapImage(new Uri(item.ArtworkUrl)); } catch { }
        }
        else
        {
            MiniArtImg.Source = new BitmapImage(new Uri("pack://application:,,,/Assets/logo.png"));
        }

        // Keep SourceCombo synced to In-App Media so hot-plug RefreshDevices() does not cut off playback.
        _suppressEvents = true;
        try
        {
            int inAppIdx = SourceOptions.ToList().FindIndex(s => s.SourceMode == 2);
            if (inAppIdx >= 0)
            {
                SourceCombo.SelectedIndex = inAppIdx;
                _settings.SourceId = SourceOptions[inAppIdx].Id;
                _settings.SourceMode = 2;
            }
        }
        finally { _suppressEvents = false; }

        int ok = NativeBridge.ss_media_play(_engine, string.IsNullOrEmpty(item.LocalPath) ? item.StreamUrl : item.LocalPath);
        UpdateLiveStatusPill(ok != 0);
        if (ok == 0)
        {
            MiniArtistTxt.Text = "Playback failed to start";
            MiniPlayPauseBtn.Content = "Play";
        }

        int lyricsGen = Interlocked.Increment(ref _lyricsGen);
        SyncedLyrics.Clear();
        if (!item.IsRadio)
        {
            var lrc = await MusicCatalogService.FetchSyncedLyricsAsync(item.Title, item.Artist);
            if (_shuttingDown || lyricsGen != Volatile.Read(ref _lyricsGen)) return;
            foreach (var l in lrc) SyncedLyrics.Add(l);
        }
    }

    private async void SaveTrackBtn_Click(object sender, RoutedEventArgs e)
    {
        e.Handled = true;
        if (sender is not System.Windows.Controls.Button btn || btn.Tag is not MusicTrackItem item) return;
        btn.IsEnabled = false;
        btn.Content = "0%";
        try
        {
            var prog = new Progress<double>(pct => btn.Content = $"{pct:F0}%");
            await MusicCatalogService.DownloadTrackAsync(item, prog);
            btn.Content = "Saved";
            RefreshLibrary();
        }
        catch
        {
            btn.Content = "Retry";
            btn.IsEnabled = true;
        }
    }

    private void MiniPlayPauseBtn_Click(object sender, RoutedEventArgs e)
    {
        if (_engine == IntPtr.Zero) return;
        NativeBridge.ss_media_get_status(_engine, out var st);
        if ((st.active == 0 || st.eof != 0) && _currentTrack != null)
        {
            _ = PlayMusicItemAsync(_currentTrack);
            return;
        }
        if (st.paused != 0)
        {
            NativeBridge.ss_media_resume(_engine);
            MiniPlayPauseBtn.Content = "Pause";
        }
        else
        {
            NativeBridge.ss_media_pause(_engine);
            MiniPlayPauseBtn.Content = "Play";
        }
    }

    private async void MiniNextBtn_Click(object sender, RoutedEventArgs e)
    {
        if (_currentTrack == null || _currentQueue.Count == 0) return;
        int idx = _currentQueue.FindIndex(x => x.Id == _currentTrack.Id);
        var next = _currentQueue[(idx + 1) % _currentQueue.Count];
        await PlayMusicItemAsync(next);
    }

    private void MiniSeekSlider_Released(object sender, MouseButtonEventArgs e)
    {
        if (_engine == IntPtr.Zero || _currentTrack?.IsRadio == true) return;
        NativeBridge.ss_media_seek(_engine, (long)MiniSeekSlider.Value);
    }

    private void MiniLyricsBtn_Click(object sender, RoutedEventArgs e)
    {
        LyricsTitleTxt.Text = _currentTrack?.Title ?? "Lyrics";
        LyricsSubtitleTxt.Text = _currentTrack != null ? $"{_currentTrack.Artist} • Synced via LRCLIB" : "Play a track to view lyrics";
        LyricsOverlay.Visibility = Visibility.Visible;
    }

    private void CloseLyricsBtn_Click(object sender, RoutedEventArgs e) => LyricsOverlay.Visibility = Visibility.Collapsed;

    private async void RadioSearchBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (RadioSearchBox.Text.Length < 3 && RadioSearchBox.Text.Length != 0) return;
        _radioDebounceCts?.Cancel();
        _radioDebounceCts?.Dispose();
        _radioDebounceCts = new CancellationTokenSource();
        var token = _radioDebounceCts.Token;
        try
        {
            await Task.Delay(250, token);
            if (!_shuttingDown) await LoadRadioAsync(reset: true);
        }
        catch (OperationCanceledException) { }
    }

    private async void RadioSearchBtn_Click(object sender, RoutedEventArgs e) => await LoadRadioAsync(reset: true);
    private async void LoadMoreRadioBtn_Click(object sender, RoutedEventArgs e) => await LoadRadioAsync(reset: false);
    private void RefreshLibraryBtn_Click(object sender, RoutedEventArgs e) => RefreshLibrary();

    private async void GlobalSearchBtn_Click(object sender, RoutedEventArgs e) => await RunGlobalSearchAsync(GlobalSearchBox.Text);
    private async void GlobalSearchBox_KeyDown(object sender, System.Windows.Input.KeyEventArgs e)
    {
        if (e.Key == Key.Enter) await RunGlobalSearchAsync(GlobalSearchBox.Text);
    }

    private async Task RunGlobalSearchAsync(string query)
    {
        if (string.IsNullOrWhiteSpace(query)) return;
        int gen = Interlocked.Increment(ref _searchGen);
        var tTask = MusicCatalogService.SearchAudiusAsync(query, 30);
        var rTask = MusicCatalogService.FetchRadioStationsAsync(query: query, offset: 0, limit: 40);
        await Task.WhenAll(tTask, rTask);
        if (_shuttingDown || gen != Volatile.Read(ref _searchGen)) return;
        SearchTracks.Clear();
        foreach (var t in tTask.Result) SearchTracks.Add(t);
        SearchRadios.Clear();
        foreach (var r in rTask.Result) SearchRadios.Add(r);
    }

    private void MoveNavGlassLens(int tabIndex, bool animate)
    {
        if (NavGlassLens == null || NavButtonsPanel == null) return;
        var navBtns = new[] { NavHomeBtn, NavExploreBtn, NavRadioBtn, NavLibraryBtn, NavSearchBtn };
        if (tabIndex < 0 || tabIndex >= navBtns.Length) return;
        var btn = navBtns[tabIndex];
        try
        {
            var pt = btn.TranslatePoint(new System.Windows.Point(0, 0), NavButtonsPanel);
            double targetX = pt.X;
            double targetW = Math.Max(48, btn.ActualWidth);
            if (animate)
            {
                var ease = new CubicEase { EasingMode = EasingMode.EaseOut };
                NavLensTransform.BeginAnimation(TranslateTransform.XProperty,
                    new DoubleAnimation(targetX, TimeSpan.FromMilliseconds(220)) { EasingFunction = ease });
                NavGlassLens.BeginAnimation(WidthProperty,
                    new DoubleAnimation(targetW, TimeSpan.FromMilliseconds(220)) { EasingFunction = ease });
            }
            else
            {
                NavLensTransform.BeginAnimation(TranslateTransform.XProperty, null);
                NavGlassLens.BeginAnimation(WidthProperty, null);
                NavLensTransform.X = targetX;
                NavGlassLens.Width = targetW;
            }
        }
        catch
        {
        }
    }

    private void SaveSettingsBtn_Click(object sender, RoutedEventArgs e)
    {
        _settings.ThemeMode = (ThemeModeCombo.SelectedItem as ComboBoxItem)?.Content?.ToString() ?? "Dark";
        _settings.FontStyle = (FontStyleCombo.SelectedItem as ComboBoxItem)?.Content?.ToString() ?? "Default";
        _settings.ReduceAnimation = ReduceAnimCheck.IsChecked == true;
        _settings.ReduceDynamicBlur = ReduceBlurCheck.IsChecked == true;
        _settings.DisableBlendEffects = DisableBlendCheck.IsChecked == true;
        _settings.LiquidGlass = GlassCheck.IsChecked == true;
        _settings.BetterGlassPerf = PerfGlassCheck.IsChecked == true;
        _settings.ProgressiveBlur = ProgressiveBlurCheck.IsChecked == true;
        _settings.FullScreenCoverArt = FullScreenCoverCheck.IsChecked == true;
        _settings.CoverArt43 = Cover43Check.IsChecked == true;
        _settings.FullScreenAlbumCover = FullAlbumCoverCheck.IsChecked == true;
        _settings.ShowTotalDuration = ShowTotalDurCheck.IsChecked == true;
        _settings.PlayerTheme = (PlayerThemeCombo.SelectedItem as ComboBoxItem)?.Content?.ToString() ?? "Default";
        _settings.AnimatedCoverArt = AnimatedCoverCheck.IsChecked == true;
        _settings.DisableArtistLoopingVideo = DisableArtistVideoCheck.IsChecked == true;
        _settings.AnimatedCoverCellular = AnimatedCellularCheck.IsChecked == true;
        _settings.ArtistSignatures = ArtistSignaturesCheck.IsChecked == true;
        _settings.HideLyricsPreview = HideLyricsPreviewCheck.IsChecked == true;
        _settings.BlurUnfocusedLyrics = BlurLyricsCheck.IsChecked == true;
        _settings.LyricsSources = (LyricsSourcesCombo.SelectedItem as ComboBoxItem)?.Content?.ToString() ?? "LRCLIB (Synced)";
        _settings.TranslationLanguage = (TranslationLangCombo.SelectedItem as ComboBoxItem)?.Content?.ToString() ?? "Follows app language";
        _settings.MinimizeToTray = MinimizeToTrayCheck.IsChecked == true;

        SaveCurrentSettings();
        ApplyAppearanceEffects();

        SaveSettingsBtn.Content = "✓ Saved!";
        Task.Delay(1600).ContinueWith(_ => Dispatcher.Invoke(() => SaveSettingsBtn.Content = "Save Settings"));
    }

    private void AppearanceToggle_Changed(object sender, RoutedEventArgs e)
    {
        if (_suppressEvents || _settings == null) return;
        ApplyAppearanceEffects();
        ScheduleSettingsSave();
    }

    private void EnableDarkWindowFrame()
    {
        try
        {
            var hwnd = new WindowInteropHelper(this).Handle;
            if (hwnd == IntPtr.Zero) return;
            int dark = 1;
            DwmSetWindowAttribute(hwnd, 20, ref dark, sizeof(int));
            int rounded = 2; // DWMWCP_ROUND
            DwmSetWindowAttribute(hwnd, 33, ref rounded, sizeof(int));
        }
        catch
        {
        }
    }

    private static bool IsSystemLightTheme()
    {
        try
        {
            using var key = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
            var val = key?.GetValue("AppsUseLightTheme");
            return val is int i && i == 1;
        }
        catch
        {
            return false;
        }
    }

    private void ApplyAppearanceEffects()
    {
        if (AmbientCanvas == null || FloatingNavPill == null || MiniPlayerBar == null) return;

        bool isLight = _settings.ThemeMode == "Light" || (_settings.ThemeMode == "System" && IsSystemLightTheme());
        bool isDark = !isLight;

        // Update DWM title bar dark/light mode
        try
        {
            var hwnd = new WindowInteropHelper(this).Handle;
            if (hwnd != IntPtr.Zero)
            {
                int darkAttr = isDark ? 1 : 0;
                DwmSetWindowAttribute(hwnd, 20, ref darkAttr, sizeof(int));
            }
        }
        catch { }

        // Update root backdrop & text polarity
        if (RootGrid != null)
        {
            RootGrid.Background = isDark
                ? new LinearGradientBrush(Color.FromRgb(0x09, 0x0C, 0x12), Color.FromRgb(0x12, 0x0E, 0x24), 45)
                : new LinearGradientBrush(Color.FromRgb(0xF1, 0xF5, 0xF9), Color.FromRgb(0xE2, 0xE8, 0xF0), 45);
        }
        Foreground = new SolidColorBrush(isDark ? Color.FromRgb(0xF1, 0xF5, 0xF9) : Color.FromRgb(0x0F, 0x17, 0x2A));
        Resources["ThemeTextBrush"] = new SolidColorBrush(isDark ? Color.FromRgb(0xF1, 0xF5, 0xF9) : Color.FromRgb(0x0F, 0x17, 0x2A));
        Resources["ThemeMutedBrush"] = new SolidColorBrush(isDark ? Color.FromRgb(0x94, 0xA3, 0xB8) : Color.FromRgb(0x47, 0x55, 0x69));

        bool glass = _settings.LiquidGlass && !_settings.ReduceDynamicBlur;
        bool useShadows = glass && !_settings.BetterGlassPerf;
        bool animate = !_settings.ReduceAnimation && glass;

        AmbientCanvas.Visibility = glass ? Visibility.Visible : Visibility.Collapsed;

        System.Windows.Media.Brush navBrush = glass
            ? (isDark
                ? new LinearGradientBrush(Color.FromArgb(0x99, 0x1A, 0x24, 0x38), Color.FromArgb(0xAA, 0x12, 0x1A, 0x2B), 45)
                : new LinearGradientBrush(Color.FromArgb(0xCC, 0xFF, 0xFF, 0xFF), Color.FromArgb(0xCC, 0xE2, 0xE8, 0xF0), 45))
            : new SolidColorBrush(isDark ? Color.FromRgb(0x14, 0x19, 0x23) : Colors.White);
        FloatingNavPill.Background = navBrush;
        FloatingNavPill.BorderBrush = new SolidColorBrush(
            isDark
                ? (glass ? Color.FromArgb(0x48, 0xFF, 0xFF, 0xFF) : Color.FromArgb(0x28, 0xFF, 0xFF, 0xFF))
                : Color.FromArgb(0x33, 0x0F, 0x17, 0x2A));
        FloatingNavPill.Effect = useShadows ? new DropShadowEffect { Color = Colors.Black, BlurRadius = 22, ShadowDepth = 4, Opacity = isDark ? 0.45 : 0.16 } : null;

        System.Windows.Media.Brush miniBrush = glass
            ? (isDark
                ? new LinearGradientBrush(Color.FromArgb(0x9E, 0x1E, 0x2B, 0x42), Color.FromArgb(0xB0, 0x11, 0x19, 0x28), 45)
                : new LinearGradientBrush(Color.FromArgb(0xD8, 0xFF, 0xFF, 0xFF), Color.FromArgb(0xCC, 0xE2, 0xE8, 0xF0), 45))
            : new SolidColorBrush(isDark ? Color.FromRgb(0x14, 0x19, 0x23) : Colors.White);
        MiniPlayerBar.Background = miniBrush;
        MiniPlayerBar.BorderBrush = new SolidColorBrush(
            isDark
                ? (glass ? Color.FromArgb(0x4C, 0xFF, 0xFF, 0xFF) : Color.FromArgb(0x28, 0xFF, 0xFF, 0xFF))
                : Color.FromArgb(0x33, 0x0F, 0x17, 0x2A));
        MiniPlayerBar.Effect = useShadows ? new DropShadowEffect { Color = Color.FromRgb(0x38, 0xBD, 0xF8), BlurRadius = 24, ShadowDepth = 0, Opacity = isDark ? 0.22 : 0.14 } : null;

        var cardBrush = new SolidColorBrush(
            isDark
                ? (glass ? Color.FromArgb(0x99, 0x14, 0x1C, 0x2B) : Color.FromRgb(0x14, 0x19, 0x23))
                : (glass ? Color.FromArgb(0xCC, 0xFF, 0xFF, 0xFF) : Colors.White));
        if (SettingsCardLeft != null) SettingsCardLeft.Background = cardBrush;
        if (SettingsCardRight != null) SettingsCardRight.Background = cardBrush;
        if (NavGlassLens != null) NavGlassLens.Visibility = glass ? Visibility.Visible : Visibility.Collapsed;

        // Apply Font preference across window
        FontFamily = _settings.FontStyle switch
        {
            "Rounded" => new System.Windows.Media.FontFamily("Segoe UI Variable, Segoe UI"),
            "Monospace" => new System.Windows.Media.FontFamily("Cascadia Code, Consolas"),
            "Clean Sans" => new System.Windows.Media.FontFamily("Segoe UI"),
            _ => new System.Windows.Media.FontFamily("Segoe UI Variable, Segoe UI")
        };

        if (animate)
        {
            OrbCyanTransform.BeginAnimation(TranslateTransform.XProperty,
                new DoubleAnimation(-140, 140, TimeSpan.FromSeconds(14)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = new SineEase() });
            OrbCyanTransform.BeginAnimation(TranslateTransform.YProperty,
                new DoubleAnimation(-150, 40, TimeSpan.FromSeconds(18)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = new SineEase() });
            OrbPurpleTransform.BeginAnimation(TranslateTransform.XProperty,
                new DoubleAnimation(520, 260, TimeSpan.FromSeconds(16)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = new SineEase() });
            OrbPurpleTransform.BeginAnimation(TranslateTransform.YProperty,
                new DoubleAnimation(240, 80, TimeSpan.FromSeconds(20)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = new SineEase() });
        }
        else
        {
            OrbCyanTransform.BeginAnimation(TranslateTransform.XProperty, null);
            OrbCyanTransform.BeginAnimation(TranslateTransform.YProperty, null);
            OrbPurpleTransform.BeginAnimation(TranslateTransform.XProperty, null);
            OrbPurpleTransform.BeginAnimation(TranslateTransform.YProperty, null);
        }
    }

    private void SetupTrayIcon()
    {
        try
        {
            var exePath = Environment.ProcessPath;
            var icon = (!string.IsNullOrEmpty(exePath) && System.IO.File.Exists(exePath))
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

    private async Task CheckForUpdatesOnStartupAsync()
    {
        var curVer = UpdateChecker.CurrentVersion.ToString(3);
        VersionBadgeTxt.Text = $"v{curVer} • Checking...";
        var (release, checkFailed) = await UpdateChecker.CheckForUpdateWithStatusAsync();
        if (_shuttingDown) return;
        _availableUpdate = release;
        if (_availableUpdate != null)
        {
            VersionBadgeBtn.Background = new SolidColorBrush(Color.FromRgb(0x3B, 0x23, 0x08));
            VersionBadgeBtn.BorderBrush = new SolidColorBrush(Color.FromRgb(0xD2, 0x99, 0x22));
            VersionDot.Fill = new SolidColorBrush(Color.FromRgb(0xF0, 0x88, 0x3E));
            VersionBadgeTxt.Foreground = new SolidColorBrush(Color.FromRgb(0xF0, 0x88, 0x3E));
            VersionBadgeTxt.Text = $"Update Available ({_availableUpdate.TagName})";

            var lastPrompt = _settings.LastUpdatePromptUtc;
            if ((!lastPrompt.HasValue || (DateTime.UtcNow - lastPrompt.Value) >= TimeSpan.FromDays(7)) && IsVisible)
            {
                _settings.LastUpdatePromptUtc = DateTime.UtcNow;
                SaveCurrentSettings();
                ShowUpdateDialog(_availableUpdate);
            }
        }
        else if (checkFailed)
        {
            VersionBadgeBtn.Background = new SolidColorBrush(Color.FromRgb(0x2D, 0x22, 0x18));
            VersionBadgeBtn.BorderBrush = new SolidColorBrush(Color.FromRgb(0x6E, 0x76, 0x81));
            VersionDot.Fill = new SolidColorBrush(Color.FromRgb(0x94, 0xA3, 0xB8));
            VersionBadgeTxt.Foreground = new SolidColorBrush(Color.FromRgb(0x94, 0xA3, 0xB8));
            VersionBadgeTxt.Text = $"v{curVer} • Offline";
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
            ShutdownCleanly();
        }) { Owner = this };
        dlg.ShowDialog();
    }

    private async void VersionBadgeBtn_Click(object sender, RoutedEventArgs e)
    {
        if (_availableUpdate != null) { ShowUpdateDialog(_availableUpdate); return; }
        VersionBadgeBtn.IsEnabled = false;
        await CheckForUpdatesOnStartupAsync();
        VersionBadgeBtn.IsEnabled = true;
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

    private void ScheduleSettingsSave()
    {
        if (_saveTimer == null) return;
        _saveTimer.Stop();
        _saveTimer.Start();
    }

    private void RefreshLocalIps()
    {
        if (_engine == IntPtr.Zero) return;
        var (_, csv) = NativeBridge.GetLocalIps(_engine);
        LocalIpTxt.Text = !string.IsNullOrEmpty(csv) ? csv : "127.0.0.1";
    }

    private void RefreshDevices()
    {
        if (_engine == IntPtr.Zero) return;
        _suppressEvents = true;
        try
        {
            var devArr = new SSDeviceInfo[32];
            int count = NativeBridge.ss_list_devices(_engine, 0, devArr, devArr.Length);
            var existingMap = Endpoints.GroupBy(e => e.Id).ToDictionary(g => g.Key, g => g.First());
            Endpoints.Clear();
            SourceOptions.Clear();

            SourceOptions.Add(new SourceDeviceOption { Id = "__IN_APP__", DisplayName = "SyncSonic In-App Music Player", SourceMode = 2 });
            SourceOptions.Add(new SourceDeviceOption { Id = "", DisplayName = "Windows System Audio (Default Loopback)", SourceMode = 0 });

            for (int i = 0; i < count; i++)
            {
                var d = devArr[i];
                if (existingMap.TryGetValue(d.id, out var existing))
                {
                    Endpoints.Add(existing);
                }
                else
                {
                    var vm = new EndpointViewModel { Id = d.id, Name = d.name, IsBluetooth = d.is_bluetooth != 0, IsDefault = d.is_default != 0 };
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
                    else if (d.is_bluetooth != 0 || d.is_default != 0)
                    {
                        vm.Enabled = true;
                        NativeBridge.ss_set_output_enabled(_engine, vm.Id, 1);
                    }
                    Endpoints.Add(vm);
                }
                SourceOptions.Add(new SourceDeviceOption { Id = d.id, DisplayName = $"Loopback: {d.name}", SourceMode = 0 });
            }

            SourceOptions.Add(new SourceDeviceOption { Id = "__TEST_TONE__", DisplayName = "Built-in Stereo Test Tone (440Hz / 554Hz)", SourceMode = 1 });
            var matchIdx = SourceOptions.ToList().FindIndex(s => s.Id == _settings.SourceId && s.SourceMode == _settings.SourceMode);
            SourceCombo.SelectedIndex = matchIdx >= 0 ? matchIdx : 0;
            if (SourceCombo.SelectedItem is SourceDeviceOption sel)
            {
                NativeBridge.ss_set_source(_engine, sel.SourceMode, sel.SourceMode == 0 ? sel.Id : "");
            }
        }
        finally
        {
            _suppressEvents = false;
        }
    }

    private void UpdateLiveStatusPill(bool running)
    {
        StartStopBtn.Content = running ? "Stop Streaming" : "Start Streaming";
        StartStopBtn.Background = new SolidColorBrush(running ? Color.FromRgb(0xDA, 0x36, 0x33) : Color.FromRgb(0x23, 0x86, 0x36));
        StatusPillTxt.Text = running ? "STREAMING LIVE" : "READY";
        StatusPillTxt.Foreground = new SolidColorBrush(running ? Color.FromRgb(0x3F, 0xB9, 0x50) : Color.FromRgb(0x94, 0xA3, 0xB8));
    }

    private void UiTimer_Tick(object? sender, EventArgs e)
    {
        if (_shuttingDown || _engine == IntPtr.Zero) return;
        if (NativeBridge.ss_poll_devices_changed(_engine) != 0)
        {
            RefreshDevices();
            RefreshLocalIps();
        }

        CapturePeakBar.Value = Math.Clamp(NativeBridge.ss_get_capture_peak(_engine) * 100.0, 0.0, 100.0);

        NativeBridge.ss_media_get_status(_engine, out var mst);
        if (!string.IsNullOrEmpty(mst.error))
        {
            MiniArtistTxt.Text = mst.error;
            MiniPlayPauseBtn.Content = "Play";
        }
        else if (mst.active != 0)
        {
            MiniPlayPauseBtn.Content = mst.paused != 0 ? "Play" : "Pause";
            MiniPosTxt.Text = TimeSpan.FromMilliseconds(Math.Max(0, mst.position_ms)).ToString(@"m\:ss");
            MiniDurTxt.Text = mst.duration_ms > 0 ? TimeSpan.FromMilliseconds(mst.duration_ms).ToString(@"m\:ss") : "LIVE";
            if (mst.duration_ms > 0 && !MiniSeekSlider.IsMouseCaptureWithin)
            {
                MiniSeekSlider.Maximum = mst.duration_ms;
                MiniSeekSlider.Value = Math.Clamp(mst.position_ms, 0, mst.duration_ms);
            }
            if (mst.eof != 0 && !_eofHandledForTrack)
            {
                _eofHandledForTrack = true;
                MiniNextBtn_Click(this, new RoutedEventArgs());
            }
        }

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
            NetClientsHeader.Text = $"Connected Listeners ({cn})";
        }
    }

    private void SourceCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressEvents || SourceCombo.SelectedItem is not SourceDeviceOption opt) return;
        NativeBridge.ss_set_source(_engine, opt.SourceMode, opt.SourceMode == 0 ? opt.Id : "");
        ScheduleSettingsSave();
    }

    private void StartStopBtn_Click(object sender, RoutedEventArgs e)
    {
        bool running = NativeBridge.ss_is_engine_running(_engine) != 0;
        if (!running)
        {
            if (NativeBridge.ss_start_engine(_engine) != 0) UpdateLiveStatusPill(true);
        }
        else
        {
            NativeBridge.ss_stop_engine(_engine);
            UpdateLiveStatusPill(false);
        }
    }

    private void RefreshBtn_Click(object sender, RoutedEventArgs e) { RefreshDevices(); RefreshLocalIps(); }

    private void CopyIpBtn_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            System.Windows.Clipboard.SetText(LocalIpTxt.Text);
            CopyIpBtn.Content = "Copied!";
            Task.Delay(1500).ContinueWith(_ => Dispatcher.Invoke(() => CopyIpBtn.Content = "Copy IP"));
        }
        catch { }
    }

    private void GuideBtn_Click(object sender, RoutedEventArgs e)
    {
        System.Windows.MessageBox.Show(
            "How SyncSonic Streams Music to Every Ear:\n\n" +
            "1. Built-In Music & 40,000+ Radio Channels:\n" +
            "   • Play tracks from Home/Explore/Radio/Library and they stream automatically to every enabled Bluetooth/wired earphone and synced Android phone.\n\n" +
            "2. External Apps (YouTube / Spotify / Movies):\n" +
            "   • In Every Ear & Settings, switch Audio Source to 'Windows System Audio (Default Loopback)'.\n\n" +
            "3. Auto-Align Delays:\n" +
            "   • Click 'Auto-Align Delays' to calibrate mismatched Bluetooth earphone latencies.",
            "SyncSonic Connectivity Guide", MessageBoxButton.OK, MessageBoxImage.Information);
    }

    private void WhisperBtn_Click(object sender, RoutedEventArgs e)
    {
        bool active = WhisperBtn.Content?.ToString()?.Contains("ON") == true;
        bool next = !active;
        NativeBridge.ss_set_whisper_mic(_engine, next ? 1 : 0, "");
        WhisperBtn.Content = next ? "Whisper Mic: ON (Ducking)" : "Whisper Mic: OFF";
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
        if (_shuttingDown || _engine == IntPtr.Zero) return;
        if (sender is not System.Windows.Controls.Button btn || btn.Tag is not EndpointViewModel vm) return;
        btn.IsEnabled = false;
        vm.CalibrationNote = "Playing chirp & listening...";
        Interlocked.Increment(ref _inFlightCalibrations);
        SSCalibrationResult res = default;
        try
        {
            IntPtr eng;
            lock (_engineLock) eng = _engine;
            if (eng != IntPtr.Zero)
            {
                res = await Task.Run(() => { NativeBridge.ss_calibrate_endpoint(eng, vm.Id, out var r); return r; });
            }
        }
        finally
        {
            Interlocked.Decrement(ref _inFlightCalibrations);
        }
        if (_shuttingDown) return;
        vm.CalibrationNote = res.message;
        btn.IsEnabled = true;
    }

    private async void AutoAlignAllBtn_Click(object sender, RoutedEventArgs e)
    {
        if (_shuttingDown || _engine == IntPtr.Zero) return;
        AutoAlignAllBtn.IsEnabled = false;
        AutoAlignAllBtn.Content = "Calibrating...";
        Interlocked.Increment(ref _inFlightCalibrations);
        int aligned = 0;
        try
        {
            IntPtr eng;
            lock (_engineLock) eng = _engine;
            if (eng != IntPtr.Zero)
            {
                aligned = await Task.Run(() => NativeBridge.ss_auto_align_all(eng));
            }
        }
        finally
        {
            Interlocked.Decrement(ref _inFlightCalibrations);
        }
        if (_shuttingDown || _engine == IntPtr.Zero) return;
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
                    if (vm.Enabled)
                        vm.CalibrationNote = aligned > 0 ? $"Aligned (+{Math.Round(vm.DelayMs)} ms)" : "Calibration failed";
                }
            }
        }
        finally { _suppressEvents = false; }
        ScheduleSettingsSave();
        AutoAlignAllBtn.Content = $"Auto-Align Delays ({aligned} OK)";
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
                ScheduleSettingsSave();
            }
        }
        else
        {
            NativeBridge.ss_stop_network_host(_engine);
            NetworkClients.Clear();
            NetClientsHeader.Text = "Connected Listeners (0)";
            NetworkHostBtn.Content = "Start Wi-Fi Room";
            NetworkHostBtn.Background = new SolidColorBrush(Color.FromRgb(0x1F, 0x6F, 0xEB));
        }
    }
}
