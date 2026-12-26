package com.syncsonic.app.audio

import java.util.concurrent.CopyOnWriteArrayList

object InAppAudioBus {
    fun interface PcmListener {
        fun onPcm48kStereo(pcm16: ShortArray, frameCount: Int)
    }

    private val listeners = CopyOnWriteArrayList<PcmListener>()

    fun addListener(listener: PcmListener) {
        listeners.addIfAbsent(listener)
    }

    fun removeListener(listener: PcmListener) {
        listeners.remove(listener)
    }

    fun publish(pcm16: ShortArray, frameCount: Int) {
        for (l in listeners) {
            l.onPcm48kStereo(pcm16, frameCount)
        }
    }
}
