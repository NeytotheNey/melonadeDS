package me.magnum.melonds.impl.roms

import me.magnum.melonds.domain.model.rom.Rom

/** Which [roms] can be dropped because their file is gone; counts only when the ROM's search directory is reachable. */
fun <R, D> selectRemovableMissingRoms(
    roms: List<R>,
    searchDirectories: List<D>,
    isUnderDirectory: (R, D) -> Boolean,
    fileExists: (R) -> Boolean,
    isDirectoryAccessible: (D) -> Boolean,
): List<R> {
    val accessibility = HashMap<D, Boolean>()
    return roms.filter { rom ->
        if (fileExists(rom)) {
            return@filter false
        }
        val directory = searchDirectories.firstOrNull { isUnderDirectory(rom, it) } ?: return@filter false
        accessibility.getOrPut(directory) { isDirectoryAccessible(directory) }
    }
}

/** Which [oldRoms], entries of directories no longer searched, can be dropped after a scan that could not match them. */
fun selectRemovableOldRoms(oldRoms: List<Rom>, isListingComplete: Boolean, hasListedGames: Boolean, unreadFileNames: Set<String>): List<Rom> {
    // Android can hide a folder for a few minutes and list it as empty, which must not clear the library
    if (!isListingComplete || !hasListedGames) {
        return emptyList()
    }
    // A listed file that could not be read may be the old entry's, so a later scan can still match it
    return oldRoms.filter { it.fileName !in unreadFileNames }
}
