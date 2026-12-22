package me.magnum.melonds.impl.roms

import me.magnum.melonds.common.Crc32
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.RomMetadata
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import java.io.ByteArrayInputStream
import java.io.InputStream
import java.io.SequenceInputStream

/** The parts of a GBA ROM header the library uses; a GBA ROM has no icon. */
object GbaRomHeader {
    const val SIZE = 0xC0
    private const val TITLE_OFFSET = 0xA0
    private const val TITLE_LENGTH = 12
    private const val GAME_CODE_OFFSET = 0xAC
    private const val GAME_CODE_LENGTH = 4
    // The two bytes mGBA checks (GBAIsROM): the entry branch's opcode byte and the header's fixed value
    private const val BRANCH_OPCODE_OFFSET = 0x03
    private const val BRANCH_OPCODE = 0xEA.toByte()
    private const val FIXED_VALUE_OFFSET = 0xB2
    private const val FIXED_VALUE = 0x96.toByte()

    data class Header(val title: String, val gameCode: String, val checksum: UInt)

    /** The header in [bytes], or null if they are too short or not a GBA ROM header. */
    fun parse(bytes: ByteArray): Header? {
        if (bytes.size < SIZE || bytes[BRANCH_OPCODE_OFFSET] != BRANCH_OPCODE || bytes[FIXED_VALUE_OFFSET] != FIXED_VALUE) {
            return null
        }

        return Header(
            title = decodeText(bytes, TITLE_OFFSET, TITLE_LENGTH),
            gameCode = decodeText(bytes, GAME_CODE_OFFSET, GAME_CODE_LENGTH),
            checksum = Crc32.compute(bytes.copyOf(SIZE)),
        )
    }

    fun read(inputStream: InputStream): Header? {
        return readBytes(inputStream)?.let(::parse)
    }

    /** The library metadata of the GBA ROM in [inputStream]; [hash] gets the whole ROM, header included, and gives its RetroAchievements hash. */
    fun getRomMetadata(inputStream: InputStream, hash: (InputStream) -> String): RomMetadata? {
        val bytes = readBytes(inputStream) ?: return null
        val header = parse(bytes) ?: return null
        val retroAchievementsHash = hash(SequenceInputStream(ByteArrayInputStream(bytes), inputStream))
        return RomMetadata(romTitle = header.title, developerName = "", isDSiWareTitle = false, retroAchievementsHash = retroAchievementsHash)
    }

    fun getRomInfo(rom: Rom, inputStream: InputStream): RomInfo? {
        val header = read(inputStream) ?: return null
        return RomInfo(header.gameCode, header.checksum, header.title, rom.name, RomSystem.GBA)
    }

    private fun readBytes(inputStream: InputStream): ByteArray? {
        val bytes = ByteArray(SIZE)
        var filled = 0
        while (filled < SIZE) {
            val read = inputStream.read(bytes, filled, SIZE - filled)
            if (read <= 0) {
                return null
            }
            filled += read
        }
        return bytes
    }

    // Header text is ASCII padded with zeros; anything else is left out
    private fun decodeText(bytes: ByteArray, offset: Int, length: Int): String {
        return bytes.copyOfRange(offset, offset + length)
            .map { it.toInt() and 0xFF }
            .takeWhile { it != 0 }
            .filter { it in 0x20..0x7E }
            .joinToString("") { it.toChar().toString() }
            .trim()
    }
}
