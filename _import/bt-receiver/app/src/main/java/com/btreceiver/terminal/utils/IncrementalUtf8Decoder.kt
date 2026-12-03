package com.btreceiver.terminal.utils

import java.nio.ByteBuffer
import java.nio.CharBuffer
import java.nio.charset.CodingErrorAction
import java.nio.charset.StandardCharsets

/**
 * Decodes a stream of raw socket reads into text, correctly handling a
 * multi-byte UTF-8 character (e.g. most Chinese characters, 3 bytes) that
 * gets split across two separate [android.bluetooth.BluetoothSocket] reads.
 *
 * Any trailing incomplete byte sequence from one [feed] call is held back
 * and prepended to the next one, instead of being decoded (and garbled) on
 * its own.
 */
class IncrementalUtf8Decoder {

    private val decoder = StandardCharsets.UTF_8.newDecoder()
        .onMalformedInput(CodingErrorAction.REPLACE)
        .onUnmappableCharacter(CodingErrorAction.REPLACE)

    private var byteBuffer = ByteBuffer.allocate(BUFFER_CAPACITY)
    private val charBuffer = CharBuffer.allocate(BUFFER_CAPACITY)

    /** Feed [len] freshly-read bytes from [bytes] and return the text decoded so far. */
    fun feed(bytes: ByteArray, len: Int): String {
        if (byteBuffer.remaining() < len) {
            // Pathological case: a byte sequence that never completes across
            // many reads. Drop the stuck bytes rather than growing forever.
            byteBuffer.clear()
        }
        byteBuffer.put(bytes, 0, len)
        byteBuffer.flip()
        charBuffer.clear()
        decoder.decode(byteBuffer, charBuffer, false)
        charBuffer.flip()
        val result = charBuffer.toString()
        byteBuffer.compact()
        return result
    }

    companion object {
        private const val BUFFER_CAPACITY = 8192
    }
}
