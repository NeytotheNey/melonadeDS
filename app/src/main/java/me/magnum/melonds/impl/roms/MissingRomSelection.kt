package me.magnum.melonds.impl.roms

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
