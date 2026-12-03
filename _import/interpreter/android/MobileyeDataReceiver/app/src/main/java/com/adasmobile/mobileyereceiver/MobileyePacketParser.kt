package com.adasmobile.mobileyereceiver

import java.nio.ByteBuffer
import java.nio.ByteOrder

sealed interface ReceiverPacket {
    data class StatusText(val text: String) : ReceiverPacket
    data class FileChunk(val offset: Long, val data: ByteArray) : ReceiverPacket
    data class RawCan(
        val timestampMs: Long,
        val id: Long,
        val dlc: Int,
        val data: ByteArray,
    ) : ReceiverPacket
    data class LiveText(val text: String) : ReceiverPacket
    data class Unknown(val type: Int, val data: ByteArray) : ReceiverPacket
}

object MobileyePacketParser {
    fun parse(packet: ByteArray): ReceiverPacket? {
        if (packet.isEmpty()) return null
        return when (val type = packet[0].toInt() and 0xFF) {
            1 -> ReceiverPacket.StatusText(packet.copyOfRange(1, packet.size).toString(Charsets.UTF_8))
            2 -> {
                if (packet.size < 5) return ReceiverPacket.Unknown(type, packet)
                val offset = ByteBuffer.wrap(packet, 1, 4).order(ByteOrder.LITTLE_ENDIAN).int.toLong() and 0xFFFF_FFFFL
                ReceiverPacket.FileChunk(offset, packet.copyOfRange(5, packet.size))
            }
            3 -> {
                if (packet.size < 22) return ReceiverPacket.Unknown(type, packet)
                val buffer = ByteBuffer.wrap(packet).order(ByteOrder.LITTLE_ENDIAN)
                buffer.position(1)
                val timestamp = buffer.long
                val id = buffer.int.toLong() and 0xFFFF_FFFFL
                val dlc = buffer.get().toInt() and 0xFF
                val data = ByteArray(8)
                buffer.get(data)
                ReceiverPacket.RawCan(timestamp, id, dlc, data)
            }
            4 -> ReceiverPacket.LiveText(packet.copyOfRange(1, packet.size).toString(Charsets.UTF_8))
            else -> ReceiverPacket.Unknown(type, packet)
        }
    }
}
