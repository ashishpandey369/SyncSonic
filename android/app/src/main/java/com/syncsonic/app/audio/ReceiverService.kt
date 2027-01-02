package com.syncsonic.app.audio

import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Context
import android.content.Intent
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicBoolean

data class ReceiverState(
    val connected: Boolean = false,
    val statusText: String = "Idle — Scanning for SyncSonic rooms",
    val hostIp: String = "",
    val rttMs: Double = 0.0,
    val driftMs: Double = 0.0,
    val queuedFrames: Int = 0,
    val packetsReceived: Long = 0,
    val peakLevel: Float = 0f,
    val discoveredRooms: List<SyncProtocol.DiscoveredRoom> = emptyList()
)

class ReceiverService : Service() {

    companion object {
        const val ACTION_START_DISCOVERY = "com.syncsonic.START_DISCOVERY"
        const val ACTION_CONNECT = "com.syncsonic.CONNECT"
        const val ACTION_DISCONNECT = "com.syncsonic.DISCONNECT"
        const val EXTRA_HOST_IP = "host_ip"
        const val EXTRA_PIN = "pin"
        const val EXTRA_CLIENT_NAME = "client_name"
        const val EXTRA_AUDIO_PORT = "audio_port"

        private val _state = MutableStateFlow(ReceiverState())
        val state: StateFlow<ReceiverState> = _state.asStateFlow()

        @Volatile
        private var activeInstance: ReceiverService? = null

        @Volatile
        private var selectedOutputIds: Set<Int> = emptySet()

        @Volatile
        private var outputConfigVersion: Int = 0

        fun setSelectedOutputDeviceIds(ids: Set<Int>) {
            selectedOutputIds = ids.toSet()
            outputConfigVersion++
        }

        fun getSelectedOutputDeviceIds(): Set<Int> = selectedOutputIds

        fun pauseDiscovery() {
            activeInstance?.stopDiscoveryLoop()
        }

        fun resumeDiscovery() {
            activeInstance?.startDiscoveryLoop()
        }

        fun updateListenerProfile(
            volume: Float,
            delayMs: Float,
            muted: Boolean,
            mono: Boolean,
            eqPreset: Int
        ) {
            activeInstance?.applyProfile(volume, delayMs, muted, mono, eqPreset)
        }
    }

    @Volatile
    private var nativePtr: Long = 0L
    private val nativeLock = Any()
    private val running = AtomicBoolean(false)
    private val connected = AtomicBoolean(false)

    private var discoveryThread: Thread? = null
    @Volatile
    private var discoverySocket: DatagramSocket? = null

    private var receiverThread: Thread? = null
    private var playbackThread: Thread? = null

    @Volatile
    private var ctrlSocket: DatagramSocket? = null
    @Volatile
    private var audioSocket: DatagramSocket? = null
    private val roomsMap = ConcurrentHashMap<String, SyncProtocol.DiscoveredRoom>()

    @Volatile
    private var targetHostIp: String = ""
    @Volatile
    private var targetAudioPort: Int = SyncProtocol.DEFAULT_AUDIO_PORT

    private class OutputWriter(val track: AudioTrack) {
        val queue = ArrayBlockingQueue<ShortArray>(4)
        val alive = AtomicBoolean(true)
        val thread = Thread {
            try {
                while (alive.get()) {
                    val frame = queue.poll(50, java.util.concurrent.TimeUnit.MILLISECONDS) ?: continue
                    val written = track.write(frame, 0, frame.size, AudioTrack.WRITE_BLOCKING)
                    if (written < 0) break
                }
            } catch (_: InterruptedException) {
            } finally {
                runCatching { track.stop() }
                runCatching { track.release() }
            }
        }.apply {
            name = "SyncSonicOutWriter"
            priority = Thread.MAX_PRIORITY
            start()
        }

        fun enqueue(pcmCopy: ShortArray) {
            if (!queue.offer(pcmCopy)) {
                queue.poll()
                queue.offer(pcmCopy)
            }
        }

        fun close() {
            alive.set(false)
            thread.interrupt()
            runCatching { thread.join(300) }
        }
    }

    override fun onCreate() {
        super.onCreate()
        activeInstance = this
        synchronized(nativeLock) {
            nativePtr = NativeEngine.nativeCreateReceiver()
        }
        createNotificationChannel()
        startDiscoveryLoop()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_CONNECT -> {
                val hostIp = intent.getStringExtra(EXTRA_HOST_IP)
                if (hostIp.isNullOrBlank()) {
                    stopForeground(STOP_FOREGROUND_REMOVE)
                    stopSelf()
                    return START_NOT_STICKY
                }
                val pin = intent.getStringExtra(EXTRA_PIN) ?: ""
                val name = intent.getStringExtra(EXTRA_CLIENT_NAME) ?: Build.MODEL
                val port = intent.getIntExtra(EXTRA_AUDIO_PORT, SyncProtocol.DEFAULT_AUDIO_PORT)
                connectToHost(hostIp, pin, name, port)
            }
            ACTION_DISCONNECT -> disconnect()
            ACTION_START_DISCOVERY -> startDiscoveryLoop()
        }
        return START_NOT_STICKY
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        disconnect()
        stopDiscoveryLoop()
        synchronized(nativeLock) {
            if (nativePtr != 0L) {
                NativeEngine.nativeDestroyReceiver(nativePtr)
                nativePtr = 0L
            }
        }
        activeInstance = null
        super.onDestroy()
    }

    fun applyProfile(volume: Float, delayMs: Float, muted: Boolean, mono: Boolean, eqPreset: Int) {
        synchronized(nativeLock) {
            if (nativePtr != 0L) {
                NativeEngine.nativeUpdateProfile(nativePtr, volume, delayMs, muted, mono, eqPreset)
            }
        }
    }

    private fun stopDiscoveryLoop() {
        running.set(false)
        discoverySocket?.close()
        discoverySocket = null
        discoveryThread?.interrupt()
        runCatching { discoveryThread?.join(600) }
        discoveryThread = null
    }

    private fun startDiscoveryLoop() {
        if (running.getAndSet(true)) return
        discoveryThread = Thread {
            var sock: DatagramSocket? = null
            try {
                sock = DatagramSocket(SyncProtocol.DEFAULT_CONTROL_PORT).apply {
                    broadcast = true
                    soTimeout = 400
                }
                discoverySocket = sock
                val buf = ByteArray(1024)
                while (running.get()) {
                    try {
                        val pkt = DatagramPacket(buf, buf.size)
                        sock.receive(pkt)
                        val hostIp = pkt.address?.hostAddress ?: continue
                        val now = System.currentTimeMillis()
                        val room = SyncProtocol.parseDiscoveryBeacon(hostIp, pkt.data, pkt.length, now)
                        if (room != null) {
                            roomsMap[hostIp] = room
                        }
                    } catch (_: Exception) {
                    }
                    val cutoff = System.currentTimeMillis() - 4000L
                    roomsMap.entries.removeIf { it.value.lastSeenMs < cutoff }
                    _state.value = _state.value.copy(
                        discoveredRooms = roomsMap.values.sortedBy { it.roomName }
                    )
                }
            } catch (_: Exception) {
            } finally {
                sock?.close()
                if (discoverySocket === sock) discoverySocket = null
                running.set(false)
            }
        }.apply {
            name = "SyncSonicDiscovery"
            start()
        }
    }

    private fun connectToHost(hostIp: String, pin: String, clientName: String, audioPort: Int) {
        disconnect()
        targetHostIp = hostIp
        targetAudioPort = audioPort
        synchronized(nativeLock) {
            if (nativePtr != 0L) NativeEngine.nativeResetReceiver(nativePtr)
        }

        val notif = NotificationCompat.Builder(this, "syncsonic_channel")
            .setContentTitle("SyncSonic Listening")
            .setContentText("Connected to $hostIp")
            .setSmallIcon(android.R.drawable.ic_lock_silent_mode_off)
            .setOngoing(true)
            .build()
        startForeground(1001, notif)

        connected.set(true)
        _state.value = _state.value.copy(
            connected = true,
            hostIp = hostIp,
            statusText = "Joining $hostIp..."
        )

        receiverThread = Thread {
            var localCtrlSock: DatagramSocket? = null
            var failed = false
            try {
                val hostAddr = InetAddress.getByName(hostIp)
                localCtrlSock = DatagramSocket().apply { soTimeout = 1500 }
                ctrlSocket = localCtrlSock
                val joinReq = SyncProtocol.buildJoinRequest(clientName, pin)
                localCtrlSock.send(DatagramPacket(joinReq, joinReq.size, hostAddr, SyncProtocol.DEFAULT_CONTROL_PORT))

                val ackBuf = ByteArray(1024)
                val ackPkt = DatagramPacket(ackBuf, ackBuf.size)
                localCtrlSock.receive(ackPkt)
                val ack = SyncProtocol.parseJoinAck(ackPkt.data, ackPkt.length)
                if (ack == null || !ack.accepted) {
                    val reason = ack?.message ?: "No response from host"
                    _state.value = _state.value.copy(connected = false, statusText = "Rejected: $reason")
                    connected.set(false)
                    failed = true
                    return@Thread
                }

                _state.value = _state.value.copy(statusText = "Synced to $hostIp")

                val aSock = DatagramSocket().apply { soTimeout = 50 }
                audioSocket = aSock

                var pingSeq = 0
                var lastPingMs = 0L
                var lastHbMs = 0L
                val buf = ByteArray(4096)
                val recvPkt = DatagramPacket(buf, buf.size)

                while (connected.get()) {
                    val nowMs = System.currentTimeMillis()
                    if (nowMs - lastPingMs >= 200L) {
                        val t1 = System.nanoTime() / 1000L
                        val ping = SyncProtocol.buildClockSync(SyncProtocol.TYPE_CLOCK_PING, pingSeq++, t1)
                        aSock.send(DatagramPacket(ping, ping.size, hostAddr, targetAudioPort))
                        lastPingMs = nowMs
                    }
                    if (nowMs - lastHbMs >= 3000L) {
                        val hb = SyncProtocol.buildSimpleControl(SyncProtocol.TYPE_HEARTBEAT)
                        localCtrlSock.send(DatagramPacket(hb, hb.size, hostAddr, SyncProtocol.DEFAULT_CONTROL_PORT))
                        lastHbMs = nowMs
                    }

                    try {
                        recvPkt.setData(buf, 0, buf.size)
                        aSock.receive(recvPkt)
                        val t4 = System.nanoTime() / 1000L
                        val hdr = SyncProtocol.parseHeader(recvPkt.data, recvPkt.length)
                        if (hdr != null) {
                            when (hdr.type) {
                                SyncProtocol.TYPE_CLOCK_PONG -> {
                                    val pong = SyncProtocol.parseClockSync(recvPkt.data, recvPkt.length)
                                    if (pong != null) {
                                        synchronized(nativeLock) {
                                            if (nativePtr != 0L) {
                                                NativeEngine.nativeRecordClockPong(nativePtr, pong.t1, pong.t2, pong.t3, t4)
                                            }
                                        }
                                    }
                                }
                                SyncProtocol.TYPE_AUDIO_FRAME -> {
                                    synchronized(nativeLock) {
                                        if (nativePtr != 0L) {
                                            NativeEngine.nativePushAudioPacket(nativePtr, recvPkt.data, recvPkt.length)
                                        }
                                    }
                                }
                            }
                        }
                    } catch (_: Exception) {
                    }
                }
            } catch (e: Exception) {
                if (connected.get()) {
                    _state.value = _state.value.copy(connected = false, statusText = "Error: ${e.message}")
                    failed = true
                }
                connected.set(false)
            } finally {
                localCtrlSock?.close()
                if (ctrlSocket === localCtrlSock) ctrlSocket = null
                audioSocket?.close()
                audioSocket = null
                if (failed) {
                    stopForeground(STOP_FOREGROUND_REMOVE)
                }
            }
        }.apply {
            name = "SyncSonicNetRecv"
            start()
        }

        playbackThread = Thread {
            val sampleRate = 48000
            val frameSamples = 480 // 10ms
            val minBuf = AudioTrack.getMinBufferSize(
                sampleRate,
                AudioFormat.CHANNEL_OUT_STEREO,
                AudioFormat.ENCODING_PCM_16BIT
            )

            fun buildTrack(preferredDeviceId: Int?): AudioTrack? {
                val trackBuilder = AudioTrack.Builder()
                    .setAudioAttributes(
                        AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_MEDIA)
                            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                            .build()
                    )
                    .setAudioFormat(
                        AudioFormat.Builder()
                            .setSampleRate(sampleRate)
                            .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .build()
                    )
                    // Minimal gaming buffer (~20 ms floor)
                    .setBufferSizeInBytes(maxOf(minBuf, frameSamples * 4 * 2))
                    .setTransferMode(AudioTrack.MODE_STREAM)
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    trackBuilder.setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                }
                val t = trackBuilder.build()
                if (t.state != AudioTrack.STATE_INITIALIZED) {
                    runCatching { t.release() }
                    return null
                }
                if (preferredDeviceId != null) {
                    val dev = DeviceInfoHelper.findOutputDeviceById(this@ReceiverService, preferredDeviceId)
                    if (dev != null) {
                        t.setPreferredDevice(dev)
                    }
                }
                t.play()
                return t
            }

            fun openSelectedWriters(): List<OutputWriter> {
                val ids = selectedOutputIds
                val tracks = if (ids.isEmpty()) {
                    listOfNotNull(buildTrack(null))
                } else {
                    ids.mapNotNull { id -> runCatching { buildTrack(id) }.getOrNull() }
                        .ifEmpty { listOfNotNull(buildTrack(null)) }
                }
                return tracks.map { OutputWriter(it) }
            }

            fun closeWriters(list: List<OutputWriter>) {
                list.forEach { it.close() }
            }

            var appliedVersion = outputConfigVersion
            var writers = openSelectedWriters()

            val pcm = ShortArray(frameSamples * 2)
            var uiTick = 0
            var nextTickNs = System.nanoTime()
            try {
                while (connected.get()) {
                    if (appliedVersion != outputConfigVersion) {
                        appliedVersion = outputConfigVersion
                        closeWriters(writers)
                        writers = openSelectedWriters()
                    }
                    val localUs = System.nanoTime() / 1000L
                    synchronized(nativeLock) {
                        if (nativePtr != 0L) {
                            NativeEngine.nativePullAudio(nativePtr, pcm, frameSamples, localUs)
                        }
                    }

                    // Fan out the exact same frame simultaneously to all output writer threads.
                    if (writers.size == 1) {
                        writers[0].enqueue(pcm.copyOf())
                    } else {
                        for (w in writers) {
                            w.enqueue(pcm.copyOf())
                        }
                    }

                    if (++uiTick % 8 == 0) {
                        val stats = synchronized(nativeLock) {
                            if (nativePtr != 0L) NativeEngine.nativeGetStats(nativePtr) else null
                        }
                        if (stats != null) {
                            _state.value = _state.value.copy(
                                rttMs = stats[0],
                                driftMs = stats[1],
                                queuedFrames = stats[2].toInt(),
                                packetsReceived = stats[3].toLong(),
                                peakLevel = stats[4].toFloat()
                            )
                        }
                    }

                    // Pace at 10 ms real-time cadence regardless of how many outputs are active.
                    nextTickNs += 10_000_000L
                    val sleepNs = nextTickNs - System.nanoTime()
                    if (sleepNs > 500_000L) {
                        Thread.sleep(sleepNs / 1_000_000L, (sleepNs % 1_000_000L).toInt())
                    } else if (sleepNs < -30_000_000L) {
                        nextTickNs = System.nanoTime()
                    }
                }
            } catch (_: InterruptedException) {
            } finally {
                closeWriters(writers)
            }
        }.apply {
            name = "SyncSonicAudioPlay"
            priority = Thread.MAX_PRIORITY
            start()
        }
    }

    private fun disconnect() {
        if (!connected.getAndSet(false)) return
        // Best-effort Leave packet to host before closing control socket
        val ip = targetHostIp
        val cs = ctrlSocket
        if (ip.isNotBlank() && cs != null && !cs.isClosed) {
            Thread {
                runCatching {
                    val leave = SyncProtocol.buildSimpleControl(SyncProtocol.TYPE_LEAVE)
                    cs.send(DatagramPacket(leave, leave.size, InetAddress.getByName(ip), SyncProtocol.DEFAULT_CONTROL_PORT))
                }
            }.start()
        }
        audioSocket?.close()
        ctrlSocket?.close()
        receiverThread?.join(1500)
        playbackThread?.join(1500)
        stopForeground(STOP_FOREGROUND_REMOVE)
        _state.value = _state.value.copy(connected = false, statusText = "Disconnected", peakLevel = 0f)
    }

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            val ch = NotificationChannel(
                "syncsonic_channel",
                "SyncSonic Audio Mesh",
                NotificationManager.IMPORTANCE_LOW
            )
            nm.createNotificationChannel(ch)
        }
    }
}
