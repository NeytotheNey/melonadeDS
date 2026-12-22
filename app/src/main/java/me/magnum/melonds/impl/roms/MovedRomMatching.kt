package me.magnum.melonds.impl.roms

import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import java.util.Collections
import java.util.IdentityHashMap

/** A library entry whose file a scan found again under another URI. */
class MovedRom(val old: Rom, val scanned: Rom)

/** Pairs each of [scannedRoms] with the old entry of the same game, each used once; among copies of one game, entries with user data go first, then the longest shared end of the path in [pathOf]. */
fun matchMovedRoms(oldRoms: List<Rom>, scannedRoms: List<Rom>, pathOf: (Rom) -> List<String>): List<MovedRom> {
    val oldRomsByFileName = oldRoms.groupBy { it.fileName }
    val candidates = scannedRoms.flatMap { scanned ->
        oldRomsByFileName[scanned.fileName].orEmpty().filter { isSameGame(it, scanned) }.map { MovedRom(it, scanned) }
    }
    val takenRoms = Collections.newSetFromMap(IdentityHashMap<Rom, Boolean>())
    val bestFirst = compareByDescending<MovedRom> { hasUserData(it.old) }.thenByDescending { countSharedPathEnd(pathOf(it.old), pathOf(it.scanned)) }
    return candidates.sortedWith(bestFirst).filter {
        val isFree = it.old !in takenRoms && it.scanned !in takenRoms
        if (isFree) {
            takenRoms.add(it.old)
            takenRoms.add(it.scanned)
        }
        isFree
    }
}

/** A file's place, read from the IDs in its URI: [names] holds the folder names and the file name in an ID like "primary:ROMs/DS/game.nds", [namesInTree] only those below the tree the user chose. */
class RomFilePath(documentId: String, treeId: String?) {
    val names = documentId.substringAfter(':').split('/')
    val namesInTree = treeId?.let { documentId.removePrefix(it).trim('/').split('/') }
}

/** The one of [roms] with the file name of [path], for a URI from before a folder change. Of several, the longest shared end of the path decides, then the same place in the chosen folder; null if they still tie, as the wrong game must not start. */
fun findRomByFilePath(roms: List<Rom>, path: RomFilePath, pathOf: (Rom) -> RomFilePath): Rom? {
    val fileName = path.names.last().ifEmpty { return null }
    val sameNameRoms = roms.filter { it.fileName == fileName }.map { it to pathOf(it) }
    if (sameNameRoms.size <= 1) {
        return sameNameRoms.firstOrNull()?.first
    }
    val closestRoms = sameNameRoms.groupBy { (_, romPath) -> countSharedPathEnd(romPath.names, path.names) }.maxBy { it.key }.value
    return closestRoms.singleOrNull()?.first
        ?: closestRoms.singleOrNull { (_, romPath) -> romPath.namesInTree != null && romPath.namesInTree == path.namesInTree }?.first
}

/** [scanned] with the data the user built up in [old]: the config, the last play and the play time. */
fun carryOverUserData(old: Rom, scanned: Rom): Rom {
    return scanned.copy(config = old.config, lastPlayed = old.lastPlayed, totalPlayTime = old.totalPlayTime)
}

private fun hasUserData(rom: Rom): Boolean {
    val scannedConfig = if (rom.isDsiWareTitle) RomConfig.forDsiWareTitle() else RomConfig.default()
    return rom.lastPlayed != null || rom.totalPlayTime.isPositive() || rom.config != scannedConfig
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
