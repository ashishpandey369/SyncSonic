package com.syncsonic.app.ui

import android.Manifest
import android.annotation.SuppressLint
import android.app.Application
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Build
import androidx.core.content.ContextCompat
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.syncsonic.app.audio.*
import com.syncsonic.app.music.*
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.withContext
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class EarProfileUi(
    val volume: Float = 1.0f,
    val delayMs: Float = 0.0f,
    val muted: Boolean = false,
    val monoDownmix: Boolean = false,
    val eqPreset: Int = 0
)

data class CalibrationUiState(
    val running: Boolean = false,
    val lastLatencyMs: Float? = null,
    val confidence: Float = 0f,
    val message: String = "Hold your Bluetooth earbuds near the phone mic and tap Run Calibration."
)

class SyncSonicViewModel(app: Application) : AndroidViewModel(app) {

    private val prefs = app.getSharedPreferences("syncsonic_prefs", Context.MODE_PRIVATE)
    val musicPlayer = SyncSonicMusicPlayer(app)

    val receiverState: StateFlow<ReceiverState> = ReceiverService.state
    val hostState: StateFlow<HostState> = HostCaptureService.state
    val playerState: StateFlow<PlayerUiState> = musicPlayer.state

    private val _appearance = MutableStateFlow(loadAppearance())
    val appearance: StateFlow<AppearanceSettings> = _appearance.asStateFlow()

    private val _selectedMood = MutableStateFlow("All")
    val selectedMood: StateFlow<String> = _selectedMood.asStateFlow()

    private val _trendingTracks = MutableStateFlow<List<MusicTrackItem>>(emptyList())
    val trendingTracks: StateFlow<List<MusicTrackItem>> = _trendingTracks.asStateFlow()

    private val _radioStations = MutableStateFlow<List<MusicTrackItem>>(emptyList())
    val radioStations: StateFlow<List<MusicTrackItem>> = _radioStations.asStateFlow()

    private val _radioLoading = MutableStateFlow(false)
    val radioLoading: StateFlow<Boolean> = _radioLoading.asStateFlow()

    private val _libraryTracks = MutableStateFlow<List<MusicTrackItem>>(emptyList())
    val libraryTracks: StateFlow<List<MusicTrackItem>> = _libraryTracks.asStateFlow()

    private val _recentTracks = MutableStateFlow<List<MusicTrackItem>>(emptyList())
    val recentTracks: StateFlow<List<MusicTrackItem>> = _recentTracks.asStateFlow()

    private val _searchTrackResults = MutableStateFlow<List<MusicTrackItem>>(emptyList())
    val searchTrackResults: StateFlow<List<MusicTrackItem>> = _searchTrackResults.asStateFlow()

    private val _searchRadioResults = MutableStateFlow<List<MusicTrackItem>>(emptyList())
    val searchRadioResults: StateFlow<List<MusicTrackItem>> = _searchRadioResults.asStateFlow()

    private val _isSearching = MutableStateFlow(false)
    val isSearching: StateFlow<Boolean> = _isSearching.asStateFlow()

    private val _lyrics = MutableStateFlow<List<LyricLine>>(emptyList())
    val lyrics: StateFlow<List<LyricLine>> = _lyrics.asStateFlow()

    private val _downloadProgress = MutableStateFlow<Map<String, Int>>(emptyMap())
    val downloadProgress: StateFlow<Map<String, Int>> = _downloadProgress.asStateFlow()

    private val _profile = MutableStateFlow(EarProfileUi())
    val profile: StateFlow<EarProfileUi> = _profile.asStateFlow()

    private val _route = MutableStateFlow(DeviceInfoHelper.inspectOutputRoute(app))
    val route: StateFlow<OutputRouteSummary> = _route.asStateFlow()

    private val _outputDevices = MutableStateFlow(DeviceInfoHelper.listOutputDevices(app))
    val outputDevices: StateFlow<List<OutputDeviceOption>> = _outputDevices.asStateFlow()

    private val _selectedOutputIds = MutableStateFlow<Set<Int>>(emptySet())
    val selectedOutputIds: StateFlow<Set<Int>> = _selectedOutputIds.asStateFlow()

    private val _calibration = MutableStateFlow(CalibrationUiState())
    val calibration: StateFlow<CalibrationUiState> = _calibration.asStateFlow()

    private val _updateInfo = MutableStateFlow<AppUpdateInfo?>(null)
    val updateInfo: StateFlow<AppUpdateInfo?> = _updateInfo.asStateFlow()

    private val _showUpdateDialog = MutableStateFlow(false)
    val showUpdateDialog: StateFlow<Boolean> = _showUpdateDialog.asStateFlow()

    private val _updateDownload = MutableStateFlow(UpdateDownloadState())
    val updateDownload: StateFlow<UpdateDownloadState> = _updateDownload.asStateFlow()

    private var currentQueue: List<MusicTrackItem> = emptyList()
    private var radioOffset = 0
    private var radioQuery = ""
    private var radioLangFilter = ""
    private var pendingInstallAfterPermission = false
    private var homeJob: Job? = null
    private var radioJob: Job? = null
    private var searchJob: Job? = null
    private var lyricsJob: Job? = null

    init {
        val intent = Intent(app, ReceiverService::class.java).apply {
            action = ReceiverService.ACTION_START_DISCOVERY
        }
        app.startService(intent)
        refreshOutputRoute()
        checkForUpdate(autoPopup = true)
        loadHomeFeed()
        loadRadioStations(reset = true)
        refreshLibrary()
    }

    override fun onCleared() {
        musicPlayer.release()
        super.onCleared()
    }

    private fun loadAppearance(): AppearanceSettings {
        val langsRaw = prefs.getString("preferred_languages", "English,Hindi") ?: "English,Hindi"
        val langs = langsRaw.split(",").map { it.trim() }.filter { it.isNotEmpty() }.ifEmpty { listOf("English") }
        val themeStr = prefs.getString("theme_mode", ThemeMode.DARK.name) ?: ThemeMode.DARK.name
        val pThemeStr = prefs.getString("player_theme", PlayerThemeMode.DEFAULT.name) ?: PlayerThemeMode.DEFAULT.name
        return AppearanceSettings(
            themeMode = runCatching { ThemeMode.valueOf(themeStr) }.getOrDefault(ThemeMode.DARK),
            fontStyle = prefs.getString("font_style", "Default") ?: "Default",
            reduceAnimation = prefs.getBoolean("reduce_animation", false),
            reduceDynamicBlur = prefs.getBoolean("reduce_dynamic_blur", false),
            disableBlendEffects = prefs.getBoolean("disable_blend_effects", false),
            liquidGlass = prefs.getBoolean("liquid_glass", true),
            betterGlassPerf = prefs.getBoolean("better_glass_perf", false),
            progressiveBlur = prefs.getBoolean("progressive_blur", true),
            fullScreenCoverArt = prefs.getBoolean("full_screen_cover_art", true),
            coverArt43 = prefs.getBoolean("cover_art_43", false),
            fullScreenAlbumCover = prefs.getBoolean("full_screen_album_cover", false),
            showTotalDuration = prefs.getBoolean("show_total_duration", false),
            playerTheme = runCatching { PlayerThemeMode.valueOf(pThemeStr) }.getOrDefault(PlayerThemeMode.DEFAULT),
            animatedCoverArt = prefs.getBoolean("animated_cover_art", true),
            disableArtistLoopingVideo = prefs.getBoolean("disable_artist_looping_video", false),
            animatedCoverCellular = prefs.getBoolean("animated_cover_cellular", false),
            artistSignatures = prefs.getBoolean("artist_signatures", false),
            hideLyricsPreview = prefs.getBoolean("hide_lyrics_preview", false),
            blurUnfocusedLyrics = prefs.getBoolean("blur_unfocused_lyrics", true),
            lyricsSources = prefs.getString("lyrics_sources", "LRCLIB (Synced)") ?: "LRCLIB (Synced)",
            translationLanguage = prefs.getString("translation_language", "Follows app language") ?: "Follows app language",
            hasSelectedLanguages = prefs.getBoolean("has_selected_languages", false),
            preferredLanguages = langs
        )
    }

    fun updateAppearance(transform: (AppearanceSettings) -> AppearanceSettings) {
        val next = transform(_appearance.value)
        _appearance.value = next
        prefs.edit()
            .putString("theme_mode", next.themeMode.name)
            .putString("font_style", next.fontStyle)
            .putBoolean("reduce_animation", next.reduceAnimation)
            .putBoolean("reduce_dynamic_blur", next.reduceDynamicBlur)
            .putBoolean("disable_blend_effects", next.disableBlendEffects)
            .putBoolean("liquid_glass", next.liquidGlass)
            .putBoolean("better_glass_perf", next.betterGlassPerf)
            .putBoolean("progressive_blur", next.progressiveBlur)
            .putBoolean("full_screen_cover_art", next.fullScreenCoverArt)
            .putBoolean("cover_art_43", next.coverArt43)
            .putBoolean("full_screen_album_cover", next.fullScreenAlbumCover)
            .putBoolean("show_total_duration", next.showTotalDuration)
            .putString("player_theme", next.playerTheme.name)
            .putBoolean("animated_cover_art", next.animatedCoverArt)
            .putBoolean("disable_artist_looping_video", next.disableArtistLoopingVideo)
            .putBoolean("animated_cover_cellular", next.animatedCoverCellular)
            .putBoolean("artist_signatures", next.artistSignatures)
            .putBoolean("hide_lyrics_preview", next.hideLyricsPreview)
            .putBoolean("blur_unfocused_lyrics", next.blurUnfocusedLyrics)
            .putString("lyrics_sources", next.lyricsSources)
            .putString("translation_language", next.translationLanguage)
            .putBoolean("has_selected_languages", next.hasSelectedLanguages)
            .putString("preferred_languages", next.preferredLanguages.joinToString(","))
            .apply()
    }

    fun setLanguages(languages: List<String>) {
        updateAppearance { it.copy(hasSelectedLanguages = true, preferredLanguages = languages) }
        loadHomeFeed()
        loadRadioStations(reset = true)
    }

    fun selectMood(mood: String) {
        _selectedMood.value = mood
        loadHomeFeed()
    }

    fun loadHomeFeed() {
        val langs = _appearance.value.preferredLanguages
        val mood = _selectedMood.value
        homeJob?.cancel()
        homeJob = viewModelScope.launch(Dispatchers.IO) {
            val tracks = MusicCatalogRepository.fetchTrending(langs, mood)
            _trendingTracks.value = tracks
        }
    }

    fun loadRadioStations(query: String = radioQuery, languageFilter: String = radioLangFilter, reset: Boolean = false) {
        if (!reset && _radioLoading.value) return
        if (reset) {
            radioJob?.cancel()
            radioOffset = 0
            radioQuery = query
            radioLangFilter = languageFilter
        }
        val reqQuery = radioQuery
        val reqLang = radioLangFilter
        val reqOffset = radioOffset
        _radioLoading.value = true
        radioJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                val batch = MusicCatalogRepository.fetchRadioStations(
                    query = reqQuery,
                    languageFilter = reqLang,
                    offset = reqOffset,
                    limit = 80
                )
                _radioStations.value = if (reset) batch else (_radioStations.value + batch).distinctBy { it.id }
                radioOffset = reqOffset + batch.size
            } finally {
                _radioLoading.value = false
            }
        }
    }

    fun performSearch(query: String) {
        val q = query.trim()
        searchJob?.cancel()
        if (q.isBlank()) {
            _searchTrackResults.value = emptyList()
            _searchRadioResults.value = emptyList()
            _isSearching.value = false
            return
        }
        _isSearching.value = true
        searchJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                val tracks = MusicCatalogRepository.searchAudius(q, 30)
                val radios = MusicCatalogRepository.fetchRadioStations(query = q, offset = 0, limit = 40)
                _searchTrackResults.value = tracks
                _searchRadioResults.value = radios
            } finally {
                _isSearching.value = false
            }
        }
    }

    fun refreshLibrary() {
        viewModelScope.launch(Dispatchers.IO) {
            _libraryTracks.value = MusicCatalogRepository.scanLocalLibrary(getApplication())
        }
    }

    fun playTrack(item: MusicTrackItem, queue: List<MusicTrackItem> = emptyList()) {
        if (queue.isNotEmpty()) currentQueue = queue
        musicPlayer.play(item)
        _recentTracks.value = (listOf(item) + _recentTracks.value.filterNot { it.id == item.id }).take(25)
        lyricsJob?.cancel()
        _lyrics.value = emptyList()
        if (!item.isRadio) {
            lyricsJob = viewModelScope.launch(Dispatchers.IO) {
                val found = MusicCatalogRepository.fetchSyncedLyrics(item.title, item.artist)
                if (playerState.value.currentTrack?.id == item.id) {
                    _lyrics.value = found
                }
            }
        }
    }

    fun playNext() {
        val cur = playerState.value.currentTrack ?: return
        val q = currentQueue.ifEmpty { _trendingTracks.value }
        if (q.isEmpty()) return
        val idx = q.indexOfFirst { it.id == cur.id }
        val next = q[(idx + 1) % q.size]
        playTrack(next, q)
    }

    fun playPrevious() {
        val cur = playerState.value.currentTrack ?: return
        val q = currentQueue.ifEmpty { _trendingTracks.value }
        if (q.isEmpty()) return
        val idx = q.indexOfFirst { it.id == cur.id }
        val prev = q[if (idx <= 0) q.lastIndex else idx - 1]
        playTrack(prev, q)
    }

    fun downloadTrack(item: MusicTrackItem) {
        if (item.isRadio || _downloadProgress.value.containsKey(item.id)) return
        viewModelScope.launch(Dispatchers.IO) {
            _downloadProgress.update { it + (item.id to 1) }
            try {
                MusicCatalogRepository.downloadTrack(getApplication(), item) { pct ->
                    _downloadProgress.update { it + (item.id to pct) }
                }
            } catch (_: Exception) {
            } finally {
                _downloadProgress.update { it - item.id }
            }
            refreshLibrary()
        }
    }

    fun checkForUpdate(autoPopup: Boolean = false) {
        viewModelScope.launch(Dispatchers.IO) {
            val info = UpdateChecker.checkForUpdate(getApplication())
            _updateInfo.value = info
            if (info != null) {
                if (!autoPopup) {
                    _showUpdateDialog.value = true
                } else {
                    val lastMs = prefs.getLong("last_update_prompt_ms", 0L)
                    val nowMs = System.currentTimeMillis()
                    val oneWeekMs = 7L * 24L * 60L * 60L * 1000L
                    if (nowMs - lastMs >= oneWeekMs) {
                        prefs.edit().putLong("last_update_prompt_ms", nowMs).apply()
                        _showUpdateDialog.value = true
                    }
                }
            }
        }
    }

    fun openUpdatePrompt() {
        if (_updateInfo.value != null) _showUpdateDialog.value = true
        else checkForUpdate(autoPopup = false)
    }

    fun dismissUpdatePrompt() {
        if (!_updateDownload.value.downloading) {
            _showUpdateDialog.value = false
        }
    }

    fun onAppResumed() {
        if (!pendingInstallAfterPermission) return
        val ctx = getApplication<Application>()
        val path = _updateDownload.value.readyToInstallPath ?: return
        val file = java.io.File(path)
        if (!file.exists()) {
            pendingInstallAfterPermission = false
            _updateDownload.value = _updateDownload.value.copy(readyToInstallPath = null, statusMessage = "")
            return
        }
        if (UpdateChecker.canInstallPackages(ctx)) {
            pendingInstallAfterPermission = false
            prepareForPackageInstall(ctx)
            val launched = UpdateChecker.installApk(ctx, file)
            if (launched) {
                _showUpdateDialog.value = false
            } else {
                _updateDownload.value = _updateDownload.value.copy(
                    statusMessage = "Permission granted! Tap Install Update."
                )
            }
        }
    }

    private fun prepareForPackageInstall(ctx: Context) {
        // Stop foreground streaming services and pause playback so cancelling install never breaks ExoPlayer.
        runCatching { ctx.stopService(Intent(ctx, ReceiverService::class.java)) }
        runCatching { ctx.stopService(Intent(ctx, HostCaptureService::class.java)) }
        runCatching { musicPlayer.stop() }
    }

    fun startInAppUpdateDownload(info: AppUpdateInfo) {
        if (_updateDownload.value.downloading) return
        val ctx = getApplication<Application>()

        val existingPath = _updateDownload.value.readyToInstallPath
        if (existingPath != null) {
            val file = java.io.File(existingPath)
            if (file.exists()) {
                if (!UpdateChecker.canInstallPackages(ctx)) {
                    pendingInstallAfterPermission = true
                    UpdateChecker.openInstallPermissionSettings(ctx)
                    _updateDownload.value = _updateDownload.value.copy(
                        statusMessage = "Allow \"Install unknown apps\" and return — install will resume automatically."
                    )
                    return
                }
                pendingInstallAfterPermission = false
                prepareForPackageInstall(ctx)
                val launched = UpdateChecker.installApk(ctx, file)
                if (launched) {
                    _showUpdateDialog.value = false
                } else {
                    _updateDownload.value = _updateDownload.value.copy(
                        statusMessage = "Tap Install Update to open the installer."
                    )
                }
                return
            } else {
                _updateDownload.value = _updateDownload.value.copy(readyToInstallPath = null)
            }
        }

        _updateDownload.value = UpdateDownloadState(
            downloading = true,
            progress = 0f,
            statusMessage = "Starting download..."
        )
        viewModelScope.launch(Dispatchers.IO) {
            try {
                val apkFile = UpdateChecker.downloadApk(ctx, info.downloadUrl) { frac, dl, total ->
                    _updateDownload.value = UpdateDownloadState(
                        downloading = true,
                        progress = frac,
                        downloadedBytes = dl,
                        totalBytes = total,
                        statusMessage = if (total > 0L) {
                            val pct = (frac * 100f).toInt().coerceIn(0, 100)
                            "Downloading update... $pct%"
                        } else {
                            "Downloading update..."
                        }
                    )
                }
                val canInstall = UpdateChecker.canInstallPackages(ctx)
                _updateDownload.value = UpdateDownloadState(
                    downloading = false,
                    progress = 1f,
                    downloadedBytes = apkFile.length(),
                    totalBytes = apkFile.length(),
                    statusMessage = if (canInstall) "Download complete! Opening installer..."
                    else "Allow \"Install unknown apps\" and return — install will resume automatically.",
                    readyToInstallPath = apkFile.absolutePath
                )
                if (canInstall) {
                    pendingInstallAfterPermission = false
                    val launched = withContext(Dispatchers.Main) {
                        prepareForPackageInstall(ctx)
                        UpdateChecker.installApk(ctx, apkFile)
                    }
                    if (launched) {
                        _showUpdateDialog.value = false
                    } else {
                        _updateDownload.value = _updateDownload.value.copy(
                            statusMessage = "Tap Install Update to open the installer."
                        )
                    }
                } else {
                    pendingInstallAfterPermission = true
                    withContext(Dispatchers.Main) {
                        UpdateChecker.openInstallPermissionSettings(ctx)
                    }
                }
            } catch (e: Exception) {
                pendingInstallAfterPermission = false
                _updateDownload.value = UpdateDownloadState(
                    downloading = false,
                    progress = 0f,
                    error = "Download failed: ${e.message ?: "Network error"}"
                )
            }
        }
    }

    fun refreshOutputRoute() {
        val ctx = getApplication<Application>()
        _route.value = DeviceInfoHelper.inspectOutputRoute(ctx)
        val devices = DeviceInfoHelper.listOutputDevices(ctx)
        _outputDevices.value = devices
        val validIds = devices.map { it.id }.toSet()
        val kept = _selectedOutputIds.value.intersect(validIds)
        val next = if (kept.isNotEmpty()) kept else devices.firstOrNull()?.let { setOf(it.id) } ?: emptySet()
        _selectedOutputIds.value = next
        ReceiverService.setSelectedOutputDeviceIds(next)
    }

    fun toggleOutputDevice(id: Int) {
        val current = _selectedOutputIds.value
        val next = if (current.contains(id)) {
            if (current.size > 1) current - id else current // keep at least 1 active
        } else {
            current + id
        }
        _selectedOutputIds.value = next
        ReceiverService.setSelectedOutputDeviceIds(next)
    }

    fun joinRoom(hostIp: String, pin: String, audioPort: Int = SyncProtocol.DEFAULT_AUDIO_PORT) {
        val ctx = getApplication<Application>()
        val intent = Intent(ctx, ReceiverService::class.java).apply {
            action = ReceiverService.ACTION_CONNECT
            putExtra(ReceiverService.EXTRA_HOST_IP, hostIp.trim())
            putExtra(ReceiverService.EXTRA_PIN, pin.trim())
            putExtra(ReceiverService.EXTRA_CLIENT_NAME, "${Build.MANUFACTURER} ${Build.MODEL}")
            putExtra(ReceiverService.EXTRA_AUDIO_PORT, audioPort)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) ctx.startForegroundService(intent)
        else ctx.startService(intent)
        pushProfile()
    }

    fun leaveRoom() {
        val ctx = getApplication<Application>()
        ctx.startService(Intent(ctx, ReceiverService::class.java).apply {
            action = ReceiverService.ACTION_DISCONNECT
        })
    }

    fun updateProfile(transform: (EarProfileUi) -> EarProfileUi) {
        _profile.value = transform(_profile.value)
        pushProfile()
    }

    private fun pushProfile() {
        val p = _profile.value
        ReceiverService.updateListenerProfile(p.volume, p.delayMs, p.muted, p.monoDownmix, p.eqPreset)
    }

    fun startInAppMusicHost(roomName: String, pin: String) {
        val ctx = getApplication<Application>()
        val intent = Intent(ctx, HostCaptureService::class.java).apply {
            action = HostCaptureService.ACTION_START_IN_APP_HOST
            putExtra(HostCaptureService.EXTRA_ROOM_NAME, roomName)
            putExtra(HostCaptureService.EXTRA_PIN, pin)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) ctx.startForegroundService(intent)
        else ctx.startService(intent)
    }

    fun startToneHost(roomName: String, pin: String) {
        val ctx = getApplication<Application>()
        val intent = Intent(ctx, HostCaptureService::class.java).apply {
            action = HostCaptureService.ACTION_START_TONE_HOST
            putExtra(HostCaptureService.EXTRA_ROOM_NAME, roomName)
            putExtra(HostCaptureService.EXTRA_PIN, pin)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) ctx.startForegroundService(intent)
        else ctx.startService(intent)
    }

    fun startSystemCaptureHost(roomName: String, pin: String, resultCode: Int, data: Intent) {
        val ctx = getApplication<Application>()
        val intent = Intent(ctx, HostCaptureService::class.java).apply {
            action = HostCaptureService.ACTION_START_CAPTURE_HOST
            putExtra(HostCaptureService.EXTRA_ROOM_NAME, roomName)
            putExtra(HostCaptureService.EXTRA_PIN, pin)
            putExtra(HostCaptureService.EXTRA_RESULT_CODE, resultCode)
            putExtra(HostCaptureService.EXTRA_RESULT_DATA, data)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) ctx.startForegroundService(intent)
        else ctx.startService(intent)
    }

    fun stopHost() {
        val ctx = getApplication<Application>()
        ctx.startService(Intent(ctx, HostCaptureService::class.java).apply {
            action = HostCaptureService.ACTION_STOP_HOST
        })
    }

    @SuppressLint("MissingPermission")
    fun runAcousticCalibration() {
        if (_calibration.value.running) return
        val ctx = getApplication<Application>()
        if (ContextCompat.checkSelfPermission(ctx, Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            _calibration.value = CalibrationUiState(running = false, message = "Microphone permission is required for calibration.")
            return
        }
        _calibration.value = CalibrationUiState(running = true, message = "Playing chirp & recording...")
        viewModelScope.launch(Dispatchers.IO) {
            val sr = 48000
            val minRec = AudioRecord.getMinBufferSize(sr, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
            if (minRec <= 0) {
                _calibration.value = CalibrationUiState(running = false, message = "48 kHz microphone capture unavailable.")
                return@launch
            }
            val recorder = AudioRecord(MediaRecorder.AudioSource.MIC, sr, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, maxOf(minRec, sr * 2))
            val chirp = NativeEngine.nativeGenerateChirpPcm16()
            val track = AudioTrack.Builder()
                .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setAudioFormat(AudioFormat.Builder().setSampleRate(sr).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                .setBufferSizeInBytes(chirp.size * 2)
                .setTransferMode(AudioTrack.MODE_STATIC)
                .build()
            try {
                if (recorder.state != AudioRecord.STATE_INITIALIZED || track.state != AudioTrack.STATE_INITIALIZED) {
                    _calibration.value = CalibrationUiState(running = false, message = "Audio hardware failed to initialize for calibration.")
                    return@launch
                }
                track.write(chirp, 0, chirp.size)
                val recorded = ShortArray(sr)
                recorder.startRecording()
                val preRoll = 4800
                var offset = 0
                while (offset < preRoll) {
                    val r = recorder.read(recorded, offset, preRoll - offset)
                    if (r <= 0) break
                    offset += r
                }
                val playbackStart = offset
                track.play()
                while (offset < sr) {
                    val r = recorder.read(recorded, offset, sr - offset)
                    if (r <= 0) break
                    offset += r
                }
                val res = NativeEngine.nativeDetectLatency(recorded, playbackStart)
                val ok = res[0] > 0.5f
                _calibration.value = CalibrationUiState(
                    running = false,
                    lastLatencyMs = if (ok) res[1] else null,
                    confidence = res[2],
                    message = if (ok) "Measured latency: %.1f ms (%.0f%%)".format(res[1], res[2] * 100f)
                    else "Chirp not detected (%.0f%%). Hold earbuds closer to mic.".format(res[2] * 100f)
                )
            } catch (e: Exception) {
                _calibration.value = CalibrationUiState(running = false, message = "Calibration failed: ${e.message}")
            } finally {
                runCatching { recorder.stop() }
                runCatching { recorder.release() }
                runCatching { track.stop() }
                runCatching { track.release() }
            }
        }
    }
}
