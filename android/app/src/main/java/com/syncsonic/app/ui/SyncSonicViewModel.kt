package com.syncsonic.app.ui

import android.annotation.SuppressLint
import android.app.Application
import android.content.Context
import android.content.Intent
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Build
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.syncsonic.app.audio.AppUpdateInfo
import com.syncsonic.app.audio.DeviceInfoHelper
import com.syncsonic.app.audio.HostCaptureService
import com.syncsonic.app.audio.HostState
import com.syncsonic.app.audio.NativeEngine
import com.syncsonic.app.audio.OutputRouteSummary
import com.syncsonic.app.audio.ReceiverService
import com.syncsonic.app.audio.ReceiverState
import com.syncsonic.app.audio.SyncProtocol
import com.syncsonic.app.audio.UpdateChecker
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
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

    val receiverState: StateFlow<ReceiverState> = ReceiverService.state
    val hostState: StateFlow<HostState> = HostCaptureService.state

    private val _profile = MutableStateFlow(EarProfileUi())
    val profile: StateFlow<EarProfileUi> = _profile.asStateFlow()

    private val _route = MutableStateFlow(DeviceInfoHelper.inspectOutputRoute(app))
    val route: StateFlow<OutputRouteSummary> = _route.asStateFlow()

    private val _calibration = MutableStateFlow(CalibrationUiState())
    val calibration: StateFlow<CalibrationUiState> = _calibration.asStateFlow()

    private val _updateInfo = MutableStateFlow<AppUpdateInfo?>(null)
    val updateInfo: StateFlow<AppUpdateInfo?> = _updateInfo.asStateFlow()

    private val _showUpdateDialog = MutableStateFlow(false)
    val showUpdateDialog: StateFlow<Boolean> = _showUpdateDialog.asStateFlow()

    init {
        val intent = Intent(app, ReceiverService::class.java).apply {
            action = ReceiverService.ACTION_START_DISCOVERY
        }
        app.startService(intent)
        checkForUpdate(autoPopup = true)
    }

    fun checkForUpdate(autoPopup: Boolean = false) {
        viewModelScope.launch(Dispatchers.IO) {
            val info = UpdateChecker.checkForUpdate(getApplication())
            _updateInfo.value = info
            if (info != null) {
                if (!autoPopup) {
                    _showUpdateDialog.value = true
                } else {
                    val prefs = getApplication<Application>().getSharedPreferences("syncsonic_prefs", Context.MODE_PRIVATE)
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
        if (_updateInfo.value != null) {
            _showUpdateDialog.value = true
        } else {
            checkForUpdate(autoPopup = false)
        }
    }

    fun dismissUpdatePrompt() {
        _showUpdateDialog.value = false
    }

    fun refreshOutputRoute() {
        _route.value = DeviceInfoHelper.inspectOutputRoute(getApplication())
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
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            ctx.startForegroundService(intent)
        } else {
            ctx.startService(intent)
        }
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

    fun startToneHost(roomName: String, pin: String) {
        val ctx = getApplication<Application>()
        val intent = Intent(ctx, HostCaptureService::class.java).apply {
            action = HostCaptureService.ACTION_START_TONE_HOST
            putExtra(HostCaptureService.EXTRA_ROOM_NAME, roomName)
            putExtra(HostCaptureService.EXTRA_PIN, pin)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            ctx.startForegroundService(intent)
        } else {
            ctx.startService(intent)
        }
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
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            ctx.startForegroundService(intent)
        } else {
            ctx.startService(intent)
        }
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
        _calibration.value = CalibrationUiState(running = true, message = "Playing chirp & recording...")

        viewModelScope.launch(Dispatchers.IO) {
            val sr = 48000
            val minRec = AudioRecord.getMinBufferSize(sr, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
            val recorder = AudioRecord(
                MediaRecorder.AudioSource.MIC,
                sr,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT,
                maxOf(minRec, sr * 2)
            )
            val chirp = NativeEngine.nativeGenerateChirpPcm16()
            val track = AudioTrack.Builder()
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build()
                )
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setSampleRate(sr)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .build()
                )
                .setBufferSizeInBytes(chirp.size * 2)
                .setTransferMode(AudioTrack.MODE_STATIC)
                .build()

            try {
                track.write(chirp, 0, chirp.size)
                val totalSamples = sr // 1.0 sec
                val recorded = ShortArray(totalSamples)
                recorder.startRecording()

                val preRoll = 4800 // 100ms
                var offset = 0
                while (offset < preRoll) {
                    val r = recorder.read(recorded, offset, preRoll - offset)
                    if (r <= 0) break
                    offset += r
                }
                val playbackStart = offset
                track.play()

                while (offset < totalSamples) {
                    val r = recorder.read(recorded, offset, totalSamples - offset)
                    if (r <= 0) break
                    offset += r
                }

                val res = NativeEngine.nativeDetectLatency(recorded, playbackStart)
                val ok = res[0] > 0.5f
                val ms = res[1]
                val conf = res[2]
                _calibration.value = CalibrationUiState(
                    running = false,
                    lastLatencyMs = if (ok) ms else null,
                    confidence = conf,
                    message = if (ok) {
                        "Measured Bluetooth/Audio latency: %.1f ms (confidence %.0f%%)".format(ms, conf * 100f)
                    } else {
                        "Chirp not clearly detected (%.0f%%). Hold earbud closer to mic.".format(conf * 100f)
                    }
                )
            } catch (e: Exception) {
                _calibration.value = CalibrationUiState(
                    running = false,
                    message = "Calibration failed: ${e.message}"
                )
            } finally {
                runCatching { recorder.stop(); recorder.release() }
                runCatching { track.stop(); track.release() }
            }
        }
    }
}
