package com.btreceiver.terminal.can

/**
 * Decodes the "ADAS Mobile Interpreter" framing that sits between the
 * Mobileye CAN bus and this app's Bluetooth SPP link (see
 * "Protocols of ADAS Mobile Interpreter 1.6.pdf" / MEInterpreter_V2.0a.xlsx).
 *
 * Every message - request or response - is a fixed 21-byte packet:
 *
 *   [0]=0x7E(DLE) [1]=0x02(STX) [2]=CMD [3]=DLC [4..18]=payload(15 bytes) [19]=0x7E(DLE) [20]=0x03(ETX)
 *
 * This class only cares about 3 response commands, each carrying one of the
 * CAN messages this app displays warning icons for:
 *   - 0xE0 -> CAN 0x700 (display & warning)
 *   - 0xE1 -> CAN 0x760 (car signals)
 *   - 0xE7 -> CAN 0x610/0x620/0x630 (side/rear camera display & warning;
 *     which of the three is identified by the "frame number" byte: 10/20/30)
 *
 * [feed] is stateful: Bluetooth socket reads can split a frame anywhere, so
 * incomplete bytes are buffered until the next call. The buffer resyncs by
 * scanning for the next DLE+STX pair whenever the expected ETX trailer isn't
 * where it should be (e.g. after garbage bytes or a dropped byte).
 */
class MobileyeInterpreterParser {

    private val buffer = mutableListOf<Byte>()

    fun feed(bytes: ByteArray): List<DecodedFrame> {
        for (b in bytes) buffer.add(b)
        val frames = mutableListOf<DecodedFrame>()

        while (true) {
            // Find the next plausible frame start (DLE, STX).
            var start = -1
            var i = 0
            while (i + 1 < buffer.size) {
                if (buffer[i] == DLE && buffer[i + 1] == STX) {
                    start = i
                    break
                }
                i++
            }
            if (start < 0) {
                // No start found. Keep a trailing lone DLE (it may be the
                // first byte of a start pair split across two feed() calls).
                if (buffer.isNotEmpty() && buffer.last() == DLE) {
                    val keep = buffer.last()
                    buffer.clear()
                    buffer.add(keep)
                } else {
                    buffer.clear()
                }
                break
            }
            if (start > 0) {
                repeat(start) { buffer.removeAt(0) }
            }
            if (buffer.size < FRAME_SIZE) break // wait for the rest of the frame

            val candidate = ByteArray(FRAME_SIZE) { buffer[it] }
            if (candidate[FRAME_SIZE - 2] == DLE && candidate[FRAME_SIZE - 1] == ETX) {
                decodeFrame(candidate)?.let { frames.add(it) }
                repeat(FRAME_SIZE) { buffer.removeAt(0) }
            } else {
                // False start (payload happened to contain 0x7E 0x02); drop
                // the leading DLE and resync from the next byte.
                buffer.removeAt(0)
            }
        }

        return frames
    }

    private fun decodeFrame(f: ByteArray): DecodedFrame? {
        val u = { idx: Int -> f[idx].toInt() and 0xFF }
        return when (u(2)) {
            0xE0 -> DecodedFrame.Frame700(
                timeIndicator = u(4),
                soundType = u(5),
                zeroSpeed = u(6) != 0,
                headwayMeasureTenths = u(7),
                noError = u(8) != 0,
                failsafe = u(9) != 0,
                maintenance = u(10) != 0,
                fcwOn = (u(11) and 0x08) != 0,
                rightLdwOn = (u(11) and 0x04) != 0,
                leftLdwOn = (u(11) and 0x02) != 0,
                ldwOff = (u(11) and 0x01) != 0,
                tsrEnabled = u(12) != 0,
                tamperAlert = u(13) != 0,
                // Firmware masks these bits from the CAN byte without
                // shifting them down, so they stay at their original bit
                // positions (bit1=PCW/FCW, bit2=danger zone).
                pedsFcw = (u(14) and 0x02) != 0,
                pedsInDz = (u(14) and 0x04) != 0,
                tsrWarningLevel = u(15),
                hwRepeatableEnabled = u(16) != 0,
                headwayWarningLevel = u(17),
            )

            0xE1 -> DecodedFrame.Frame760(
                highBeam = u(4) != 0,
                lowBeam = u(5) != 0,
                wipers = u(6) != 0,
                rightSignal = u(7) != 0,
                leftSignal = u(8) != 0,
                brakes = u(9) != 0,
                speedAvailable = u(10) != 0,
                speedKmh = u(14),
            )

            0xE7 -> {
                val camera = Camera.fromFrameNumber(u(4)) ?: return null
                DecodedFrame.FrameCamera(
                    camera = camera,
                    timeIndicator = u(5),
                    soundType = u(6),
                    zeroSpeed = u(7) != 0,
                    noError = u(8) != 0,
                    failsafe = u(9) != 0,
                    maintenance = u(10) != 0,
                    pedsFcw = (u(11) and 0x01) != 0,
                    pedsInDz = (u(11) and 0x02) != 0,
                )
            }

            else -> null
        }
    }

    companion object {
        private const val DLE: Byte = 0x7E
        private const val STX: Byte = 0x02
        private const val ETX: Byte = 0x03
        private const val FRAME_SIZE = 21
    }
}

enum class Camera {
    REAR_LEFT, // CAN 0x610
    REAR_RIGHT, // CAN 0x620
    FRONT_SIDE, // CAN 0x630
    ;

    companion object {
        // The interpreter firmware writes the source CAN ID's low byte here
        // (0x610/0x620/0x630 -> 0x10/0x20/0x30), not a decimal frame count.
        fun fromFrameNumber(n: Int): Camera? = when (n) {
            0x10 -> REAR_LEFT
            0x20 -> REAR_RIGHT
            0x30 -> FRONT_SIDE
            else -> null
        }
    }
}

sealed class DecodedFrame {
    data class Frame700(
        val timeIndicator: Int,
        val soundType: Int,
        val zeroSpeed: Boolean,
        val headwayMeasureTenths: Int,
        val noError: Boolean,
        val failsafe: Boolean,
        val maintenance: Boolean,
        val fcwOn: Boolean,
        val rightLdwOn: Boolean,
        val leftLdwOn: Boolean,
        val ldwOff: Boolean,
        val tsrEnabled: Boolean,
        val tamperAlert: Boolean,
        val pedsFcw: Boolean,
        val pedsInDz: Boolean,
        val tsrWarningLevel: Int,
        val hwRepeatableEnabled: Boolean,
        val headwayWarningLevel: Int,
    ) : DecodedFrame()

    data class Frame760(
        val highBeam: Boolean,
        val lowBeam: Boolean,
        val wipers: Boolean,
        val rightSignal: Boolean,
        val leftSignal: Boolean,
        val brakes: Boolean,
        val speedAvailable: Boolean,
        val speedKmh: Int,
    ) : DecodedFrame()

    data class FrameCamera(
        val camera: Camera,
        val timeIndicator: Int,
        val soundType: Int,
        val zeroSpeed: Boolean,
        val noError: Boolean,
        val failsafe: Boolean,
        val maintenance: Boolean,
        val pedsFcw: Boolean,
        val pedsInDz: Boolean,
    ) : DecodedFrame()
}
