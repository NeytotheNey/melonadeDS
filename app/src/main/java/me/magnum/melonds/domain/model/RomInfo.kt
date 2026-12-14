package me.magnum.melonds.domain.model

import me.magnum.melonds.domain.model.rom.RomSystem

/** [gameTitle] is the ROM header's short title; [gameName] is the name the system shows. */
data class RomInfo(
    val gameCode: String,
    val headerChecksum: UInt,
    val gameTitle: String,
    val gameName: String,
    val system: RomSystem = RomSystem.DS,
) {
    fun headerChecksumString(): String {
        return headerChecksum.toString(16).padStart(8, '0').uppercase()
    }
}