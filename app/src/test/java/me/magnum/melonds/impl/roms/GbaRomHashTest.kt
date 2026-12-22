package me.magnum.melonds.impl.roms

import org.junit.Assert.assertEquals
import org.junit.Test
import java.io.ByteArrayInputStream
import java.io.InputStream

class GbaRomHashTest {

    /** Gives [bytes] at most [chunk] bytes a read, as an archive entry can. */
    private class ChunkedStream(private val bytes: ByteArray, private val chunk: Int) : InputStream() {
        private var position = 0

        override fun read(): Int = if (position < bytes.size) bytes[position++].toInt() and 0xFF else -1

        override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
            if (position >= bytes.size) return -1
            val count = minOf(chunk, length, bytes.size - position)
            bytes.copyInto(buffer, offset, position, position + count)
            position += count
            return count
        }
    }

    /** [remaining] zero bytes, without holding them. */
    private class ZeroStream(private var remaining: Long) : InputStream() {
        override fun read(): Int = if (remaining-- > 0) 0 else -1

        override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
            if (remaining <= 0) return -1
            val count = minOf(length.toLong(), remaining).toInt()
            buffer.fill(0, offset, offset + count)
            remaining -= count
            return count
        }
    }

    @Test
    fun theHashIsTheMd5OfTheWholeStream() {
        assertEquals("9e107d9d372bb6826bd81d3542a419d6", GbaRomHash.compute(ByteArrayInputStream("The quick brown fox jumps over the lazy dog".toByteArray())))
    }

    @Test
    fun aStreamReadInSmallChunksGivesTheSameHash() {
        val bytes = ByteArray(100_000) { (it % 251).toByte() }

        assertEquals("28cb595c158e9b74e34ae9e8da710fff", GbaRomHash.compute(ChunkedStream(bytes, 7)))
    }

    @Test
    fun aRomOfTheLargestCartridgeSizeIsHashed() {
        assertEquals("58f06dd588d8ffb3beb46ada6309436b", GbaRomHash.compute(ZeroStream(GbaRomHash.MAX_ROM_BYTES)))
    }

    @Test
    fun aFileOverTheLargestCartridgeSizeHasNoHash() {
        assertEquals("", GbaRomHash.compute(ZeroStream(GbaRomHash.MAX_ROM_BYTES + 1)))
    }
}
