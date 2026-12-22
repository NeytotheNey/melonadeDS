package me.magnum.melonds.impl.roms

import me.magnum.melonds.domain.model.rom.Rom

/** The library entry after a scan read [scanned] again: [existing] with the scanned fields, or null when they are all the same. */
fun mergeScannedRom(existing: Rom, scanned: Rom): Rom? {
    val isUnchanged = existing.name == scanned.name &&
        existing.developerName == scanned.developerName &&
        existing.isDsiWareTitle == scanned.isDsiWareTitle &&
        existing.retroAchievementsHash == scanned.retroAchievementsHash &&
        existing.system == scanned.system &&
        existing.fileSize == scanned.fileSize &&
        existing.fileLastModified == scanned.fileLastModified
    if (isUnchanged) {
        return null
    }
    // The config, play times and last play are the user's, so only the fields the scan reads are taken
    return existing.copy(
        name = scanned.name,
        developerName = scanned.developerName,
        isDsiWareTitle = scanned.isDsiWareTitle,
        retroAchievementsHash = scanned.retroAchievementsHash,
        system = scanned.system,
        fileSize = scanned.fileSize,
        fileLastModified = scanned.fileLastModified,
    )
}

/** Whether a listed file of this [size] and [lastModified] is the one [cached] was read from; an unknown or zero value never matches. */
fun isRomFileUnchanged(cached: Rom?, size: Long?, lastModified: Long?): Boolean {
    if (cached == null || size == null || lastModified == null || size <= 0L || lastModified <= 0L) {
        return false
    }
    return cached.fileSize == size && cached.fileLastModified == lastModified
}
