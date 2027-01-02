package com.syncsonic.app.audio

import java.nio.ByteBuffer
import java.nio.ByteOrder

object SyncProtocol {
    const val MAGIC: Int = 0x53594E43 // "SYNC"
    const val VERSION: Short = 1
    const val DEFAULT_CONTROL_PORT = 47200
    const val DEFAULT_AUDIO_PORT = 47201
    const val HEADER_SIZE = 12

    const val TYPE_DISCOVERY_BEACON: Byte = 1
    const val TYPE_JOIN_REQUEST: Byte = 2
    const val TYPE_JOIN_ACK: Byte = 3
    const val TYPE_LEAVE: Byte = 4
    const val TYPE_AUDIO_FRAME: Byte = 5
    const val TYPE_CLOCK_PING: Byte = 6
    const val TYPE_CLOCK_PONG: Byte = 7
    const val TYPE_HEARTBEAT: Byte = 8

    data class DiscoveredRoom(
        val hostIp: String,
        val roomName: String,
        val audioPort: Int,
        val requiresPin: Boolean,
        val clientCount: Int,
        val lastSeenMs: Long
    )

    data class JoinAck(
        val accepted: Boolean,
        val codec: Int,
        val channels: Int,
        val sampleRate: Int,
        val sessionId: Int,
        val hostTimeUs: Long,
        val message: String
    )

    data class ClockSync(
        val seq: Int,
        val t1: Long,
        val t2: Long,
        val t3: Long
    )

    data class ParsedHeader(
        val type: Byte,
        val payloadSize: Int
    )

    fun parseHeader(buf: ByteArray, len: Int): ParsedHeader? {
        if (len < HEADER_SIZE) return null
        val bb = ByteBuffer.wrap(buf, 0, len).order(ByteOrder.LITTLE_ENDIAN)
        val magic = bb.int
        val ver = bb.short
        val type = bb.get()
        bb.get() // flags
        val payloadSize = bb.int
        if (magic != MAGIC || ver != VERSION || payloadSize < 0 || payloadSize > len - HEADER_SIZE) {
            return null
        }
        return ParsedHeader(type, payloadSize)
    }

    private fun wrapPacket(type: Byte, payload: ByteArray): ByteArray {
        val bb = ByteBuffer.allocate(HEADER_SIZE + payload.size).order(ByteOrder.LITTLE_ENDIAN)
        bb.putInt(MAGIC)
        bb.putShort(VERSION)
        bb.put(type)
        bb.put(0)
        bb.putInt(payload.size)
        bb.put(payload)
        return bb.array()
    }

    private fun putFixedCString(bb: ByteBuffer, value: String, size: Int) {
        val bytes = value.toByteArray(Charsets.UTF_8)
        var copyLen = minOf(bytes.size, size - 1)
        // Avoid splitting a multibyte UTF-8 sequence at the boundary
        if (copyLen < bytes.size) {
            while (copyLen > 0 && (bytes[copyLen].toInt() and 0xC0) == 0x80) {
                copyLen--
            }
        }
        if (copyLen > 0) bb.put(bytes, 0, copyLen)
        repeat(size - copyLen) { bb.put(0) }
    }

    private fun readFixedCString(bb: ByteBuffer, size: Int): String {
        val arr = ByteArray(size)
        bb.get(arr)
        val zeroIdx = arr.indexOf(0)
        val len = if (zeroIdx >= 0) zeroIdx else size
        return String(arr, 0, len, Charsets.UTF_8)
    }

    fun buildDiscoveryBeacon(
        roomName: String,
        audioPort: Int,
        requiresPin: Boolean,
        codec: Int,
        sampleRate: Int,
        channels: Int,
        clientCount: Int
    ): ByteArray {
        val bb = ByteBuffer.allocate(60).order(ByteOrder.LITTLE_ENDIAN)
        putFixedCString(bb, roomName, 48)
        bb.putShort(audioPort.toShort())
        bb.put(if (requiresPin) 1 else 0)
        bb.put(codec.toByte())
        bb.putInt(sampleRate)
        bb.putShort(channels.toShort())
        bb.putShort(clientCount.toShort())
        return wrapPacket(TYPE_DISCOVERY_BEACON, bb.array())
    }

    fun parseDiscoveryBeacon(hostIp: String, buf: ByteArray, len: Int, nowMs: Long): DiscoveredRoom? {
        val hdr = parseHeader(buf, len) ?: return null
        if (hdr.type != TYPE_DISCOVERY_BEACON || hdr.payloadSize < 60) return null
        val bb = ByteBuffer.wrap(buf, HEADER_SIZE, hdr.payloadSize).order(ByteOrder.LITTLE_ENDIAN)
        val name = readFixedCString(bb, 48).ifBlank { "SyncSonic Room" }
        val audioPort = bb.short.toInt() and 0xFFFF
        val reqPin = bb.get().toInt() != 0
        bb.get() // codec
        bb.int // sampleRate
        bb.short // channels
        val clientCount = bb.short.toInt() and 0xFFFF
        return DiscoveredRoom(hostIp, name, audioPort, reqPin, clientCount, nowMs)
    }

    fun buildJoinRequest(clientName: String, pin: String, preferredCodec: Int = 1): ByteArray {
        val bb = ByteBuffer.allocate(62).order(ByteOrder.LITTLE_ENDIAN)
        putFixedCString(bb, clientName, 48)
        putFixedCString(bb, pin, 12)
        bb.putShort(preferredCodec.toShort())
        return wrapPacket(TYPE_JOIN_REQUEST, bb.array())
    }

    fun parseJoinRequest(buf: ByteArray, len: Int): Pair<String, String>? {
        val hdr = parseHeader(buf, len) ?: return null
        if (hdr.type != TYPE_JOIN_REQUEST || hdr.payloadSize < 62) return null
        val bb = ByteBuffer.wrap(buf, HEADER_SIZE, hdr.payloadSize).order(ByteOrder.LITTLE_ENDIAN)
        val name = readFixedCString(bb, 48).ifBlank { "Android Listener" }
        val pin = readFixedCString(bb, 12)
        return name to pin
    }

    fun buildJoinAck(
        accepted: Boolean,
        codec: Int,
        channels: Int,
        sampleRate: Int,
        sessionId: Int,
        hostTimeUs: Long,
        message: String
    ): ByteArray {
        val bb = ByteBuffer.allocate(84).order(ByteOrder.LITTLE_ENDIAN)
        bb.put(if (accepted) 1 else 0)
        bb.put(codec.toByte())
        bb.putShort(channels.toShort())
        bb.putInt(sampleRate)
        bb.putInt(sessionId)
        bb.putLong(hostTimeUs)
        putFixedCString(bb, message, 64)
        return wrapPacket(TYPE_JOIN_ACK, bb.array())
    }

    fun parseJoinAck(buf: ByteArray, len: Int): JoinAck? {
        val hdr = parseHeader(buf, len) ?: return null
        if (hdr.type != TYPE_JOIN_ACK || hdr.payloadSize < 84) return null
        val bb = ByteBuffer.wrap(buf, HEADER_SIZE, hdr.payloadSize).order(ByteOrder.LITTLE_ENDIAN)
        val accepted = bb.get().toInt() != 0
        val codec = bb.get().toInt() and 0xFF
        val channels = bb.short.toInt() and 0xFFFF
        val sampleRate = bb.int
        val sessionId = bb.int
        val hostTimeUs = bb.long
        val msg = readFixedCString(bb, 64)
        return JoinAck(accepted, codec, channels, sampleRate, sessionId, hostTimeUs, msg)
    }

    fun buildClockSync(type: Byte, seq: Int, t1: Long, t2: Long = 0, t3: Long = 0): ByteArray {
        val bb = ByteBuffer.allocate(28).order(ByteOrder.LITTLE_ENDIAN)
        bb.putInt(seq)
        bb.putLong(t1)
        bb.putLong(t2)
        bb.putLong(t3)
        return wrapPacket(type, bb.array())
    }

    fun parseClockSync(buf: ByteArray, len: Int): ClockSync? {
        val hdr = parseHeader(buf, len) ?: return null
        if ((hdr.type != TYPE_CLOCK_PING && hdr.type != TYPE_CLOCK_PONG) || hdr.payloadSize < 28) return null
        val bb = ByteBuffer.wrap(buf, HEADER_SIZE, hdr.payloadSize).order(ByteOrder.LITTLE_ENDIAN)
        return ClockSync(bb.int, bb.long, bb.long, bb.long)
    }

    fun buildSimpleControl(type: Byte): ByteArray = wrapPacket(type, ByteArray(0))
}
