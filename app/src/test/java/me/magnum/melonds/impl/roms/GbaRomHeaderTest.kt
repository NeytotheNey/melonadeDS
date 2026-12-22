package me.magnum.melonds.impl.roms

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test
import java.io.ByteArrayInputStream
import java.io.InputStream

class GbaRomHeaderTest {

    private fun header(title: String, gameCode: String): ByteArray {
        val bytes = ByteArray(0x200)
        bytes[0x03] = 0xEA.toByte()
        title.toByteArray(Charsets.US_ASCII).copyInto(bytes, 0xA0)
        gameCode.toByteArray(Charsets.US_ASCII).copyInto(bytes, 0xAC)
        bytes[0xB2] = 0x96.toByte()
        return bytes
    }

    @Test
    fun titleAndGameCodeAreRead() {
        val parsed = GbaRomHeader.parse(header("POKEMON EMER", "BPEE"))

        assertEquals("POKEMON EMER", parsed?.title)
        assertEquals("BPEE", parsed?.gameCode)
    }

    @Test
    fun zeroPaddingEndsTheTitle() {
        assertEquals("METROID4", GbaRomHeader.parse(header("METROID4", "AMTE"))?.title)
    }

    @Test
    fun headerWithoutTheFixedValueIsNotARom() {
        val bytes = header("GAME", "ABCD").apply { this[0xB2] = 0 }

        assertNull(GbaRomHeader.parse(bytes))
    }

    @Test
    fun headerWithoutTheEntryBranchIsNotARom() {
        val bytes = header("GAME", "ABCD").apply { this[0x03] = 0 }

        assertNull(GbaRomHeader.parse(bytes))
    }

    @Test
    fun shortFileIsNotARom() {
        assertNull(GbaRomHeader.read(ByteArrayInputStream(ByteArray(0x80))))
    }

    @Test
    fun headerIsReadFromAStreamThatGivesFewBytesAtATime() {
        val bytes = header("ZELDA", "BZME")
        // Like an archive entry, which can return fewer bytes than asked for
        val trickle = object : InputStream() {
            private var position = 0

            override fun read(): Int = if (position < bytes.size) bytes[position++].toInt() and 0xFF else -1

            override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
                if (position >= bytes.size) return -1
                buffer[offset] = bytes[position++]
                return 1
            }
        }

        val parsed = GbaRomHeader.read(trickle)
        assertNotNull(parsed)
        assertEquals("ZELDA", parsed?.title)
    }

    @Test
    fun metadataHashIsTakenOverTheWholeRom() {
        val rom = header("GAME", "ABCD")
        var hashedBytes: ByteArray? = null

        val metadata = GbaRomHeader.getRomMetadata(ByteArrayInputStream(rom)) { stream -> hashedBytes = stream.readBytes(); "hash" }

        assertEquals("hash", metadata?.retroAchievementsHash)
        assertEquals("GAME", metadata?.romTitle)
        assertArrayEquals(rom, hashedBytes)
    }

    @Test
    fun aFileThatIsNotARomIsNotHashed() {
        val metadata = GbaRomHeader.getRomMetadata(ByteArrayInputStream(ByteArray(0x200))) { throw AssertionError("hashed") }

        assertNull(metadata)
    }
}
