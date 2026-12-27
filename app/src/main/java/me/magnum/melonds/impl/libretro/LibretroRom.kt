package me.magnum.melonds.impl.libretro

import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.roms.processors.RomFileProcessor
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import java.io.InputStream
import java.util.Locale
import java.util.zip.CRC32

/** A ROM as matching sees it; both reads open the file, and null means that it couldn't be read. */
class LibretroRom(
    val hash: String,
    val fileStem: String,
    val bannerTitle: String,
    val readGameCode: () -> String?,
    val readCrc32: (ensureActive: () -> Unit) -> String?,
)

/** Turns the library's ROMs into what libretro's DS database can match; it has no DSiWare, and GBA is another database. */
class LibretroRomReader(private val romFileProcessorFactory: RomFileProcessorFactory) {

    fun matchableRoms(roms: List<Rom>): List<LibretroRom> {
        return roms.filter { it.system == RomSystem.DS && !it.isDsiWareTitle && it.retroAchievementsHash.isNotBlank() }.map { rom ->
            LibretroRom(
                hash = rom.retroAchievementsHash,
                fileStem = rom.fileName.substringBeforeLast('.'),
                bannerTitle = rom.name,
                readGameCode = { processorFor(rom)?.getRomInfo(rom)?.gameCode },
                readCrc32 = { ensureActive -> readCrc32(rom, ensureActive) },
            )
        }
    }

    private fun readCrc32(rom: Rom, ensureActive: () -> Unit): String? {
        return try {
            processorFor(rom)?.readRom(rom) { crc32Of(it, ensureActive = ensureActive) }
        } catch (e: Exception) {
            // A cancelled read ends here too, maybe as an error of the archive's
            ensureActive()
            // Providers and archives fail in many ways, and any of them only means that this ROM stays unmatched for now
            DebugLog.warn(DebugLog.TAG, "Could not read a ROM to match it", e)
            null
        }
    }

    private fun processorFor(rom: Rom): RomFileProcessor? = romFileProcessorFactory.getFileRomProcessorForFileName(rom.fileName)
}

// Twice the largest DS card, for an archive that never ends
private const val MAX_ROM_BYTES = 1L shl 30

/** The CRC32 of [input] as the DATs write it; past [maxBytes] it is of the start only, which matches nothing. */
internal fun crc32Of(input: InputStream, maxBytes: Long = MAX_ROM_BYTES, ensureActive: () -> Unit): String {
    val crc32 = CRC32()
    val buffer = ByteArray(64 * 1024)
    var total = 0L
    while (total < maxBytes) {
        ensureActive()
        val read = input.read(buffer)
        if (read < 0) break
        crc32.update(buffer, 0, read)
        total += read
    }
    return "%08X".format(Locale.ROOT, crc32.value)
}
