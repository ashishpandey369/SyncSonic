package com.syncsonic.app

import com.syncsonic.app.audio.SyncProtocol
import com.syncsonic.app.audio.UpdateChecker
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

class SyncProtocolTest {
    @Test
    fun discoveryBeaconRoundTrip() {
        val pkt = SyncProtocol.buildDiscoveryBeacon("LivingRoom", 47201, true, 1, 48000, 2, 3)
        val parsed = SyncProtocol.parseDiscoveryBeacon("192.168.1.10", pkt, pkt.size, 1000L)
        assertNotNull(parsed)
        assertEquals("LivingRoom", parsed!!.roomName)
        assertEquals(47201, parsed.audioPort)
        assertTrue(parsed.requiresPin)
        assertEquals(3, parsed.clientCount)
    }

    @Test
    fun joinRequestAndAckRoundTrip() {
        val req = SyncProtocol.buildJoinRequest("Galaxy S24", "4321", 1)
        val parsedReq = SyncProtocol.parseJoinRequest(req, req.size)
        assertNotNull(parsedReq)
        assertEquals("Galaxy S24", parsedReq!!.first)
        assertEquals("4321", parsedReq.second)

        val ack = SyncProtocol.buildJoinAck(true, 1, 2, 48000, 105, 999888777L, "Connected")
        val parsedAck = SyncProtocol.parseJoinAck(ack, ack.size)
        assertNotNull(parsedAck)
        assertTrue(parsedAck!!.accepted)
        assertEquals(105, parsedAck.sessionId)
        assertEquals(999888777L, parsedAck.hostTimeUs)
        assertEquals("Connected", parsedAck.message)
    }

    @Test
    fun clockSyncRoundTrip() {
        val pkt = SyncProtocol.buildClockSync(SyncProtocol.TYPE_CLOCK_PONG, 7, 100L, 200L, 250L)
        val parsed = SyncProtocol.parseClockSync(pkt, pkt.size)
        assertNotNull(parsed)
        assertEquals(7, parsed!!.seq)
        assertEquals(100L, parsed.t1)
        assertEquals(200L, parsed.t2)
        assertEquals(250L, parsed.t3)
    }

    @Test
    fun parseHeaderRejectsOverflowAndBadMagic() {
        val bb = ByteBuffer.allocate(SyncProtocol.HEADER_SIZE).order(ByteOrder.LITTLE_ENDIAN)
        bb.putInt(SyncProtocol.MAGIC)
        bb.putShort(SyncProtocol.VERSION)
        bb.put(SyncProtocol.TYPE_AUDIO_FRAME)
        bb.put(0)
        bb.putInt(0x7FFFFFF8) // would overflow HEADER_SIZE + payloadSize
        assertNull(SyncProtocol.parseHeader(bb.array(), SyncProtocol.HEADER_SIZE))

        val badMagic = bb.array().copyOf()
        badMagic[0] = 0
        assertNull(SyncProtocol.parseHeader(badMagic, badMagic.size))
        assertNull(SyncProtocol.parseHeader(bb.array(), 4))
    }

    @Test
    fun utf8RoomNameTruncationNeverSplitsCodepoint() {
        val longUtf8 = "é".repeat(40) // 2 bytes per char -> 80 bytes
        val pkt = SyncProtocol.buildDiscoveryBeacon(longUtf8, 47201, false, 1, 48000, 2, 0)
        val parsed = SyncProtocol.parseDiscoveryBeacon("127.0.0.1", pkt, pkt.size, 0L)
        assertNotNull(parsed)
        assertFalse(parsed!!.roomName.contains('\uFFFD'))
    }

    @Test
    fun updateVersionComparison() {
        assertTrue(UpdateChecker.isNewerVersion("1.2.0", "v1.2.1"))
        assertTrue(UpdateChecker.isNewerVersion("1.2.0", "v2.0.0"))
        assertFalse(UpdateChecker.isNewerVersion("1.2.0", "v1.2.0"))
        assertFalse(UpdateChecker.isNewerVersion("1.2.0", "v1.1.2"))
        // Pre-release must NOT compare newer than stable release of the same version
        assertFalse(UpdateChecker.isNewerVersion("1.4.0", "v1.4.0-alpha.2"))
        assertTrue(UpdateChecker.isNewerVersion("1.4.0-alpha.2", "v1.4.0"))
    }
}
