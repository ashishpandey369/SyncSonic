package com.syncsonic.app.audio

object NativeEngine {
    init {
        System.loadLibrary("syncsonic_jni")
    }

    external fun nativeCreateReceiver(): Long
    external fun nativeDestroyReceiver(ptr: Long)
    external fun nativeResetReceiver(ptr: Long)
    external fun nativeRecordClockPong(ptr: Long, t1: Long, t2: Long, t3: Long, t4: Long)
    external fun nativePushAudioPacket(ptr: Long, packet: ByteArray, len: Int): Boolean
    external fun nativePullAudio(ptr: Long, outPcm: ShortArray, frames: Int, localNowUs: Long): Float
    external fun nativeUpdateProfile(
        ptr: Long,
        volume: Float,
        delayMs: Float,
        muted: Boolean,
        mono: Boolean,
        eqPreset: Int
    )

    // Returns [rttMs, driftMs, queuedFrames, packetsReceived, peak]
    external fun nativeGetStats(ptr: Long): DoubleArray

    external fun nativeEncodeAudioFrame(
        pcm16In: ShortArray,
        frames: Int,
        seq: Int,
        ptsUs: Long,
        codecType: Int
    ): ByteArray?

    external fun nativeGenerateChirpPcm16(): ShortArray
    // Returns [success(0/1), latencyMs, confidence]
    external fun nativeDetectLatency(recordedMonoPcm16: ShortArray, playbackStartSample: Int): FloatArray
}
