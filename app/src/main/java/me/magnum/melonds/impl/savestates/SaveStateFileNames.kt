package me.magnum.melonds.impl.savestates

import me.magnum.melonds.domain.model.rom.RomSystem

/** The file names of a ROM's save state slots; a GBA game's carry ".gba", so a DS and a GBA game with one name never share a slot. */
object SaveStateFileNames {

    fun slotFileName(romFileName: String, system: RomSystem, slot: Int): String {
        return "${slotPrefix(romFileName, system)}$slot"
    }

    /** The slot (0 to 8) that [fileName] holds for this ROM, or null when it is not one of its slots. */
    fun slotOf(fileName: String, romFileName: String, system: RomSystem): Int? {
        val prefix = slotPrefix(romFileName, system)
        if (fileName.length != prefix.length + 1 || !fileName.startsWith(prefix)) {
            return null
        }
        // Only ASCII '0' to '8': digitToIntOrNull() also takes other scripts' digits, which slotFileName() never writes
        return fileName.last().takeIf { it in '0'..'8' }?.let { it - '0' }
    }

    private fun slotPrefix(romFileName: String, system: RomSystem): String {
        return when (system) {
            RomSystem.DS -> "$romFileName.ml"
            RomSystem.GBA -> "$romFileName.gba.ml"
        }
    }
}
