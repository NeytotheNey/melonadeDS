package me.magnum.melonds.impl.roms

import me.magnum.melonds.domain.model.rom.Rom
import java.util.Collections
import java.util.IdentityHashMap

/** A library entry whose file a scan found again under another URI. */
class MovedRom(val old: Rom, val scanned: Rom)

/** Pairs each of [scannedRoms] with the old entry of the same game, each used once; copies of one game pair by the end of their path in [pathOf]. */
fun matchMovedRoms(oldRoms: List<Rom>, scannedRoms: List<Rom>, pathOf: (Rom) -> List<String>): List<MovedRom> {
    val oldRomsByFileName = oldRoms.groupBy { it.fileName }
    val candidates = scannedRoms.flatMap { scanned ->
        oldRomsByFileName[scanned.fileName].orEmpty().filter { isSameGame(it, scanned) }.map { MovedRom(it, scanned) }
    }
    val takenRoms = Collections.newSetFromMap(IdentityHashMap<Rom, Boolean>())
    return candidates.sortedByDescending { countSharedPathEnd(pathOf(it.old), pathOf(it.scanned)) }.filter {
        val isFree = it.old !in takenRoms && it.scanned !in takenRoms
        if (isFree) {
            takenRoms.add(it.old)
            takenRoms.add(it.scanned)
        }
        isFree
    }
}

/** [scanned] with the data the user built up in [old]: the config, the last play and the play time. */
fun carryOverUserData(old: Rom, scanned: Rom): Rom {
    return scanned.copy(config = old.config, lastPlayed = old.lastPlayed, totalPlayTime = old.totalPlayTime)
}

private fun isSameGame(old: Rom, scanned: Rom): Boolean {
    if (old.fileName.isEmpty() || old.fileName != scanned.fileName || old.system != scanned.system || old.retroAchievementsHash != scanned.retroAchievementsHash) {
        return false
    }
    val oldSize = old.fileSize?.takeIf { it > 0 }
    val scannedSize = scanned.fileSize?.takeIf { it > 0 }
    // With a size unknown only the hash can tell two files of one name apart, and a GBA file over the size limit has none
    return if (oldSize == null || scannedSize == null) old.retroAchievementsHash.isNotEmpty() else oldSize == scannedSize
}

private fun countSharedPathEnd(path: List<String>, otherPath: List<String>): Int {
    return path.asReversed().zip(otherPath.asReversed()).takeWhile { (name, otherName) -> name == otherName }.size
}
