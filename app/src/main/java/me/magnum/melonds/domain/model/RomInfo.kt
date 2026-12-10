package me.magnum.melonds.domain.model

/** [gameTitle] is the ROM header's short title; [gameName] is the name the system shows. */
data class RomInfo(
    val gameCode: String,
    val headerChecksum: UInt,
    val gameTitle: String,
    val gameName: String,
) {
    fun headerChecksumString(): String {
        return headerChecksum.toString(16).padStart(8, '0').uppercase()
    }
}