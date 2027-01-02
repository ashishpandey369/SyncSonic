package com.syncsonic.app.audio

import android.annotation.SuppressLint
import android.app.Activity
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioPlaybackCaptureConfiguration
import android.media.AudioRecord
import android.media.projection.MediaProjection
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import kotlin.math.sin

data class HostState(
    val broadcasting: Boolean = false,
    val roomName: String = "Android SyncSonic",
    val clientCount: Int = 0,
    val statusText: String = "Host idle"
)

class HostCaptureService : Service() {

    companion object {
        const val ACTION_START_TONE_HOST = "com.syncsonic.HOST_TONE"
        const val ACTION_START_IN_APP_HOST = "com.syncsonic.HOST_IN_APP"
        const val ACTION_START_CAPTURE_HOST = "com.syncsonic.HOST_CAPTURE"
        const val ACTION_STOP_HOST = "com.syncsonic.HOST_STOP"
        const val EXTRA_ROOM_NAME = "room_name"
        const val EXTRA_PIN = "pin"
        const val EXTRA_RESULT_CODE = "result_code"
        const val EXTRA_RESULT_DATA = "result_data"

        private val _state = MutableStateFlow(HostState())
        val state: StateFlow<HostState> = _state.asStateFlow()
    }

    private data class ClientEndpoint(
        val sessionId: Int,
        val name: String,
        val address: InetAddress,
        @Volatile var controlPort: Int,
        @Volatile var audioPort: Int,
        @Volatile var hasAudioPort: Boolean,
        @Volatile var lastSeenMs: Long
    )

    private val running = AtomicBoolean(false)
    private val clients = ConcurrentHashMap<String, ClientEndpoint>()
    private val nextSession = AtomicInteger(200)
    private val seqGen = AtomicInteger(0)
    private val workerThreads = mutableListOf<Thread>()

    @Volatile
    private var ctrlSocket: DatagramSocket? = null
    @Volatile
    private var audioSocket: DatagramSocket? = null
    @Volatile
    private var mediaProjection: MediaProjection? = null

    private var roomName = "Android SyncSonic"
    private var pin = ""

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_STOP_HOST -> {
                stopHosting()
                stopSelf()
            }
            ACTION_START_TONE_HOST -> {
                roomName = intent.getStringExtra(EXTRA_ROOM_NAME)?.ifBlank { null } ?: "Android SyncSonic"
                pin = intent.getStringExtra(EXTRA_PIN) ?: ""
                startHosting(mode = 0, resultCode = 0, resultData = null)
            }
            ACTION_START_IN_APP_HOST -> {
                roomName = intent.getStringExtra(EXTRA_ROOM_NAME)?.ifBlank { null } ?: "SyncSonic Music Room"
                pin = intent.getStringExtra(EXTRA_PIN) ?: ""
                startHosting(mode = 2, resultCode = 0, resultData = null)
            }
            ACTION_START_CAPTURE_HOST -> {
                roomName = intent.getStringExtra(EXTRA_ROOM_NAME)?.ifBlank { null } ?: "Android SyncSonic"
                pin = intent.getStringExtra(EXTRA_PIN) ?: ""
                val rc = intent.getIntExtra(EXTRA_RESULT_CODE, Activity.RESULT_CANCELED)
                @Suppress("DEPRECATION")
                val data = intent.getParcelableExtra<Intent>(EXTRA_RESULT_DATA)
                startHosting(mode = 1, resultCode = rc, resultData = data)
            }
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        stopHosting()
        super.onDestroy()
    }

    @SuppressLint("MissingPermission")
    private fun startHosting(mode: Int, resultCode: Int, resultData: Intent?) {
        // mode: 0 = TestTone, 1 = SystemCapture, 2 = InAppMusicTee
        stopHosting()
        // Release ReceiverService discovery socket on port 47200 before binding host control socket.
        ReceiverService.pauseDiscovery()
        ensureChannel()
        val notif = NotificationCompat.Builder(this, "syncsonic_host_channel")
            .setContentTitle("SyncSonic Broadcasting")
            .setContentText("Room: $roomName")
            .setSmallIcon(android.R.drawable.ic_media_play)
            .setOngoing(true)
            .build()
        val fgsType = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            if (mode == 1) ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION
            else ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
        } else 0
        try {
            ServiceCompat.startForeground(this, 1002, notif, fgsType)
        } catch (e: Exception) {
            _state.value = HostState(false, roomName, 0, "Host error: ${e.message}")
            ReceiverService.resumeDiscovery()
            stopSelf()
            return
        }

        val cSock: DatagramSocket
        val aSock: DatagramSocket
        try {
            cSock = DatagramSocket(SyncProtocol.DEFAULT_CONTROL_PORT).apply {
                broadcast = true
                soTimeout = 150
            }
            aSock = DatagramSocket(SyncProtocol.DEFAULT_AUDIO_PORT).apply {
                soTimeout = 150
            }
        } catch (e: Exception) {
            _state.value = HostState(false, roomName, 0, "Port bind failed: ${e.message}")
            stopForeground(STOP_FOREGROUND_REMOVE)
            ReceiverService.resumeDiscovery()
            stopSelf()
            return
        }
        ctrlSocket = cSock
        audioSocket = aSock
        running.set(true)

        val label = when (mode) {
            1 -> "Streaming Android System Audio"
            2 -> "Streaming In-App SyncSonic Music"
            else -> "Streaming Built-in Test Tone"
        }
        _state.value = HostState(true, roomName, 0, label)

        fun addWorker(name: String, block: () -> Unit) {
            val t = Thread(block, name).apply { start() }
            synchronized(workerThreads) { workerThreads.add(t) }
        }

        fun pruneStaleClients() {
            val cutoff = System.currentTimeMillis() - 15_000L
            val removed = clients.entries.removeIf { it.value.lastSeenMs < cutoff }
            if (removed) {
                _state.value = _state.value.copy(clientCount = clients.size)
            }
        }

        // Control loop (Join / Leave / Heartbeat)
        addWorker("SyncSonicHostCtrl") {
            val buf = ByteArray(1024)
            while (running.get()) {
                try {
                    val pkt = DatagramPacket(buf, buf.size)
                    cSock.receive(pkt)
                    val hdr = SyncProtocol.parseHeader(pkt.data, pkt.length) ?: continue
                    val key = "${pkt.address.hostAddress}:${pkt.port}"
                    when (hdr.type) {
                        SyncProtocol.TYPE_JOIN_REQUEST -> {
                            val req = SyncProtocol.parseJoinRequest(pkt.data, pkt.length) ?: continue
                            val accepted = pin.isEmpty() || pin == req.second
                            val sid = if (accepted) nextSession.incrementAndGet() else 0
                            if (accepted) {
                                clients[key] = ClientEndpoint(
                                    sid, req.first, pkt.address, pkt.port, pkt.port, false, System.currentTimeMillis()
                                )
                            }
                            val ack = SyncProtocol.buildJoinAck(
                                accepted, 1, 2, 48000, sid, System.nanoTime() / 1000L,
                                if (accepted) "Connected" else "Invalid PIN"
                            )
                            cSock.send(DatagramPacket(ack, ack.size, pkt.address, pkt.port))
                            _state.value = _state.value.copy(clientCount = clients.size)
                        }
                        SyncProtocol.TYPE_HEARTBEAT -> {
                            clients[key]?.lastSeenMs = System.currentTimeMillis()
                        }
                        SyncProtocol.TYPE_LEAVE -> {
                            clients.remove(key)
                            _state.value = _state.value.copy(clientCount = clients.size)
                        }
                    }
                } catch (_: Exception) {
                }
                pruneStaleClients()
            }
        }

        // ClockPong responder
        addWorker("SyncSonicHostClock") {
            val buf = ByteArray(512)
            while (running.get()) {
                try {
                    val pkt = DatagramPacket(buf, buf.size)
                    aSock.receive(pkt)
                    val t2 = System.nanoTime() / 1000L
                    val ping = SyncProtocol.parseClockSync(pkt.data, pkt.length) ?: continue
                    val ip = pkt.address.hostAddress
                    if (ip != null) {
                        val sameIp = clients.values.filter { it.address.hostAddress == ip }
                        val target = sameIp.firstOrNull { it.hasAudioPort && it.audioPort == pkt.port }
                            ?: (if (sameIp.size == 1) sameIp.first() else sameIp.firstOrNull { !it.hasAudioPort })
                        target?.apply {
                            audioPort = pkt.port
                            hasAudioPort = true
                            lastSeenMs = System.currentTimeMillis()
                        }
                    }
                    val pong = SyncProtocol.buildClockSync(SyncProtocol.TYPE_CLOCK_PONG, ping.seq, ping.t1, t2, System.nanoTime() / 1000L)
                    aSock.send(DatagramPacket(pong, pong.size, pkt.address, pkt.port))
                } catch (_: Exception) {
                }
            }
        }

        // Discovery beacon
        addWorker("SyncSonicHostBeacon") {
            val bcastAddr = InetAddress.getByName("255.255.255.255")
            while (running.get()) {
                try {
                    val beacon = SyncProtocol.buildDiscoveryBeacon(
                        roomName, SyncProtocol.DEFAULT_AUDIO_PORT, pin.isNotEmpty(), 1, 48000, 2, clients.size
                    )
                    cSock.send(DatagramPacket(beacon, beacon.size, bcastAddr, SyncProtocol.DEFAULT_CONTROL_PORT))
                } catch (_: Exception) {
                }
                try {
                    Thread.sleep(1000)
                } catch (_: InterruptedException) {
                    break
                }
            }
        }

        // Audio Capture + Broadcast loop
        if (mode == 2) {
            // Bounded queue keeps JNI encode + UDP send off ExoPlayer's audio thread.
            val txQueue = ArrayBlockingQueue<Pair<ShortArray, Int>>(6)
            val busListener = InAppAudioBus.PcmListener { pcm, frames ->
                if (!running.get() || clients.isEmpty()) return@PcmListener
                val copy = pcm.copyOf()
                if (!txQueue.offer(copy to frames)) {
                    txQueue.poll()
                    txQueue.offer(copy to frames)
                }
            }
            InAppAudioBus.addListener(busListener)
            addWorker("SyncSonicHostInAppTx") {
                try {
                    while (running.get()) {
                        val item = txQueue.poll(50, TimeUnit.MILLISECONDS) ?: continue
                        if (clients.isEmpty()) continue
                        // Low-latency 20 ms gaming presentation target
                        val ptsUs = (System.nanoTime() / 1000L) + 20_000L
                        val pktBytes = NativeEngine.nativeEncodeAudioFrame(
                            item.first, item.second, seqGen.getAndIncrement(), ptsUs, 1
                        )
                        if (pktBytes != null) {
                            clients.values.forEach { client ->
                                runCatching {
                                    aSock.send(DatagramPacket(pktBytes, pktBytes.size, client.address, client.audioPort))
                                }
                            }
                        }
                    }
                } catch (_: InterruptedException) {
                } finally {
                    InAppAudioBus.removeListener(busListener)
                }
            }
            return
        }

        addWorker("SyncSonicHostAudio") {
            val frameSamples = 480
            val pcm = ShortArray(frameSamples * 2)
            var record: AudioRecord? = null

            if (mode == 1 && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && resultData != null) {
                val mpm = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
                mediaProjection = mpm.getMediaProjection(resultCode, resultData)
                val proj = mediaProjection
                if (proj != null) {
                    proj.registerCallback(object : MediaProjection.Callback() {
                        override fun onStop() {
                            stopHosting()
                            stopSelf()
                        }
                    }, Handler(Looper.getMainLooper()))
                    val cfg = AudioPlaybackCaptureConfiguration.Builder(proj)
                        .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                        .addMatchingUsage(AudioAttributes.USAGE_GAME)
                        .build()
                    val minRecBuf = AudioRecord.getMinBufferSize(
                        48000, AudioFormat.CHANNEL_IN_STEREO, AudioFormat.ENCODING_PCM_16BIT
                    ).coerceAtLeast(frameSamples * 4)
                    val rec = AudioRecord.Builder()
                        .setAudioFormat(
                            AudioFormat.Builder()
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .setSampleRate(48000)
                                .setChannelMask(AudioFormat.CHANNEL_IN_STEREO)
                                .build()
                        )
                        // Minimal low-latency gaming capture buffer
                        .setBufferSizeInBytes(maxOf(minRecBuf, frameSamples * 4 * 2))
                        .setAudioPlaybackCaptureConfig(cfg)
                        .build()
                    if (rec.state == AudioRecord.STATE_INITIALIZED) {
                        record = rec
                        rec.startRecording()
                    } else {
                        runCatching { rec.release() }
                    }
                }
            }

            var phaseL = 0.0
            var phaseR = 0.0
            val incL = 2.0 * Math.PI * 440.0 / 48000.0
            val incR = 2.0 * Math.PI * 554.365 / 48000.0
            var nextTickNs = System.nanoTime()

            try {
                while (running.get()) {
                    var framesReady = frameSamples
                    if (record != null) {
                        val read = record.read(pcm, 0, pcm.size)
                        if (read <= 0) {
                            Thread.sleep(2)
                            continue
                        }
                        framesReady = read / 2
                        if (framesReady <= 0) continue
                    } else {
                        for (f in 0 until frameSamples) {
                            pcm[f * 2] = (sin(phaseL) * 7000.0).toInt().toShort()
                            pcm[f * 2 + 1] = (sin(phaseR) * 7000.0).toInt().toShort()
                            phaseL += incL
                            phaseR += incR
                        }
                        nextTickNs += 10_000_000L
                        val sleepNs = nextTickNs - System.nanoTime()
                        if (sleepNs > 500_000L) {
                            Thread.sleep(sleepNs / 1_000_000L, (sleepNs % 1_000_000L).toInt())
                        } else if (sleepNs < -40_000_000L) {
                            nextTickNs = System.nanoTime()
                        }
                    }

                    if (clients.isNotEmpty()) {
                        // Low-latency 20 ms gaming presentation target
                        val ptsUs = (System.nanoTime() / 1000L) + 20_000L
                        val pktBytes = NativeEngine.nativeEncodeAudioFrame(
                            pcm, framesReady, seqGen.getAndIncrement(), ptsUs, 1
                        )
                        if (pktBytes != null) {
                            clients.values.forEach { client ->
                                try {
                                    aSock.send(DatagramPacket(pktBytes, pktBytes.size, client.address, client.audioPort))
                                } catch (_: Exception) {
                                }
                            }
                        }
                    }
                }
            } catch (_: InterruptedException) {
            } finally {
                if (record != null) {
                    runCatching { record.stop() }
                    runCatching { record.release() }
                }
            }
        }
    }

    private fun stopHosting() {
        if (!running.getAndSet(false)) return
        ctrlSocket?.close()
        audioSocket?.close()
        ctrlSocket = null
        audioSocket = null
        val threads = synchronized(workerThreads) {
            val copy = workerThreads.toList()
            workerThreads.clear()
            copy
        }
        threads.forEach { it.interrupt() }
        threads.forEach { if (it !== Thread.currentThread()) runCatching { it.join(600) } }
        mediaProjection?.stop()
        mediaProjection = null
        clients.clear()
        stopForeground(STOP_FOREGROUND_REMOVE)
        _state.value = HostState(false, roomName, 0, "Host idle")
        ReceiverService.resumeDiscovery()
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            nm.createNotificationChannel(
                NotificationChannel("syncsonic_host_channel", "SyncSonic Broadcast Host", NotificationManager.IMPORTANCE_LOW)
            )
        }
    }
}
