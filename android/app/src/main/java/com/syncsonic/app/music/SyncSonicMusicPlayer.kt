package com.syncsonic.app.music

import android.content.Context
import android.net.Uri
import android.os.Handler
import android.os.Looper
import androidx.annotation.OptIn
import androidx.media3.common.AudioAttributes
import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.Player
import androidx.media3.common.audio.AudioProcessor
import androidx.media3.common.audio.BaseAudioProcessor
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.exoplayer.audio.DefaultAudioSink
import com.syncsonic.app.audio.InAppAudioBus
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.roundToInt

data class PlayerUiState(
    val currentTrack: MusicTrackItem? = null,
    val isPlaying: Boolean = false,
    val isLoading: Boolean = false,
    val positionMs: Long = 0L,
    val durationMs: Long = 0L,
    val error: String? = null
)

@OptIn(UnstableApi::class)
private class SyncSonicAudioTeeProcessor : BaseAudioProcessor() {
    private var srcRate = 48000
    private var srcChannels = 2
    private val accum48k = ShortArray(480 * 2 * 16)
    private var accumCount = 0

    override fun onConfigure(inputAudioFormat: AudioProcessor.AudioFormat): AudioProcessor.AudioFormat {
        if (inputAudioFormat.encoding != C.ENCODING_PCM_16BIT) {
            return AudioProcessor.AudioFormat.NOT_SET
        }
        srcRate = inputAudioFormat.sampleRate.coerceAtLeast(8000)
        srcChannels = inputAudioFormat.channelCount.coerceIn(1, 8)
        return inputAudioFormat
    }

    override fun queueInput(inputBuffer: ByteBuffer) {
        val remaining = inputBuffer.remaining()
        if (remaining == 0) return

        val outBuf = replaceOutputBuffer(remaining)
        val dup = inputBuffer.duplicate().order(ByteOrder.LITTLE_ENDIAN)
        outBuf.put(inputBuffer)
        outBuf.flip()

        // Tap PCM16 into InAppAudioBus (converted to 48kHz stereo 480-frame chunks)
        val bytesPerFrame = srcChannels * 2
        val inFrames = remaining / bytesPerFrame
        if (inFrames > 0) {
            val outFrames = ((inFrames.toDouble() * 48000.0) / srcRate).roundToInt().coerceAtLeast(1)
            val tmp = ShortArray(inFrames * srcChannels)
            dup.asShortBuffer().get(tmp)

            for (f in 0 until outFrames) {
                val srcIdx = ((f.toDouble() * inFrames) / outFrames).toInt().coerceIn(0, inFrames - 1)
                val l = tmp[srcIdx * srcChannels]
                val r = if (srcChannels >= 2) tmp[srcIdx * srcChannels + 1] else l
                if (accumCount * 2 + 1 < accum48k.size) {
                    accum48k[accumCount * 2] = l
                    accum48k[accumCount * 2 + 1] = r
                    accumCount++
                }
                if (accumCount >= 480) {
                    val frame = ShortArray(480 * 2)
                    System.arraycopy(accum48k, 0, frame, 0, 480 * 2)
                    InAppAudioBus.publish(frame, 480)
                    accumCount = 0
                }
            }
        }
    }

    override fun onReset() {
        accumCount = 0
    }
}

@OptIn(UnstableApi::class)
class SyncSonicMusicPlayer(context: Context) {
    private val appContext = context.applicationContext
    private val mainHandler = Handler(Looper.getMainLooper())
    private val teeProcessor = SyncSonicAudioTeeProcessor()

    private val _state = MutableStateFlow(PlayerUiState())
    val state: StateFlow<PlayerUiState> = _state.asStateFlow()

    private val player: ExoPlayer

    private val ticker = object : Runnable {
        override fun run() {
            val dur = player.duration.takeIf { it != C.TIME_UNSET && it > 0 } ?: 0L
            _state.value = _state.value.copy(
                isPlaying = player.isPlaying,
                isLoading = player.playbackState == Player.STATE_BUFFERING,
                positionMs = player.currentPosition.coerceAtLeast(0L),
                durationMs = dur
            )
            mainHandler.postDelayed(this, 300)
        }
    }

    init {
        val renderersFactory = object : DefaultRenderersFactory(appContext) {
            override fun buildAudioSink(
                context: Context,
                enableFloatOutput: Boolean,
                enableAudioTrackPlaybackParams: Boolean
            ): AudioSink {
                return DefaultAudioSink.Builder(context)
                    .setAudioProcessors(arrayOf(teeProcessor))
                    .build()
            }
        }
        player = ExoPlayer.Builder(appContext, renderersFactory)
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(C.USAGE_MEDIA)
                    .setContentType(C.AUDIO_CONTENT_TYPE_MUSIC)
                    .build(),
                true
            )
            .build()

        player.addListener(object : Player.Listener {
            override fun onIsPlayingChanged(isPlaying: Boolean) {
                _state.value = _state.value.copy(isPlaying = isPlaying)
            }

            override fun onPlaybackStateChanged(playbackState: Int) {
                _state.value = _state.value.copy(
                    isLoading = playbackState == Player.STATE_BUFFERING
                )
            }

            override fun onPlayerError(error: androidx.media3.common.PlaybackException) {
                _state.value = _state.value.copy(
                    isLoading = false,
                    isPlaying = false,
                    error = error.localizedMessage ?: "Playback failed"
                )
            }
        })
        mainHandler.post(ticker)
    }

    fun play(item: MusicTrackItem) {
        val uri = if (item.localPath.isNotBlank()) Uri.parse(item.streamUrl) else Uri.parse(item.streamUrl)
        val mediaItem = MediaItem.Builder()
            .setUri(uri)
            .setMediaMetadata(
                MediaMetadata.Builder()
                    .setTitle(item.title)
                    .setArtist(item.artist)
                    .build()
            )
            .build()

        _state.value = PlayerUiState(
            currentTrack = item,
            isPlaying = false,
            isLoading = true,
            positionMs = 0L,
            durationMs = item.durationSec * 1000L
        )
        player.setMediaItem(mediaItem)
        player.prepare()
        player.playWhenReady = true
    }

    fun togglePlayPause() {
        if (player.isPlaying) player.pause() else player.play()
    }

    fun seekTo(ms: Long) {
        player.seekTo(ms.coerceAtLeast(0L))
    }

    fun stop() {
        player.stop()
        _state.value = _state.value.copy(isPlaying = false, isLoading = false, positionMs = 0L)
    }

    fun release() {
        mainHandler.removeCallbacks(ticker)
        player.release()
    }
}
