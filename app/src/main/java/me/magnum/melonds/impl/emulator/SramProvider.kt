package me.magnum.melonds.impl.emulator

import android.net.Uri
import me.magnum.melonds.common.uridelegates.UriHandler
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.savestates.ExactNameFileCreation

/** A ROM's save file and its folder, kept for the session so each state load can back the save up. */
data class SramLocation(val sramUri: Uri, val directoryUri: Uri, val sramFileName: String)

/** Where a ROM's save is or would go; [sramUri] is null when there is no .sav yet. */
data class SramTarget(val directoryUri: Uri, val sramFileName: String, val sramUri: Uri?)

class SramProvider(
    private val settingsRepository: SettingsRepository,
    private val uriHandler: UriHandler,
) {

    @Throws(SramLoadException::class)
    fun getSramForRom(rom: Rom): SramLocation {
        val target = findSramForRom(rom)
        target.sramUri?.let { return SramLocation(it, target.directoryUri, target.sramFileName) }
        return SramLocation(createSram(target), target.directoryUri, target.sramFileName)
    }

    /** Finds the ROM's save without making one; throws [RomFolderUnreadableException] when the ROM's folder lists empty. */
    @Throws(SramLoadException::class)
    fun findSramForRom(rom: Rom): SramTarget {
        val rootDirUri = settingsRepository.getSaveFileDirectory(rom)

        val rootDocument = uriHandler.getUriTreeDocument(rootDirUri) ?: throw SramLoadException("Cannot create root document: $rootDirUri")
        val romDocument = uriHandler.getUriDocument(rom.uri)

        val romFileName = romDocument?.name ?: throw SramLoadException("Cannot determine SRAM file name: ${romDocument?.uri}")
        val sramFileName = romFileName.replaceAfterLast('.', "sav", "$romFileName.sav")

        // Only saves next to the ROM are checked: that folder can't list empty while the ROM opens.
        val isRomFolder = rom.parentTreeUri?.let { uriHandler.getUriTreeDocument(it)?.uri } == rootDocument.uri
        // A failed listing reads as empty, as listFiles() gave
        val lookup = SramFileLookup.find(uriHandler.listChildren(rootDocument.uri).orEmpty(), { it.name }, sramFileName, isRomFolder)
        val sramUri = when (lookup) {
            is SramFileLookup.Result.Found -> lookup.file.uri
            SramFileLookup.Result.RomFolderUnreadable -> throw RomFolderUnreadableException("The ROM's folder lists as empty: ${rootDocument.uri}")
            SramFileLookup.Result.Missing -> null
        }
        return SramTarget(rootDirUri, sramFileName, sramUri)
    }

    /** Makes the empty .sav that [findSramForRom] didn't find. */
    @Throws(SramLoadException::class)
    fun createSram(target: SramTarget): Uri {
        val sramFileName = target.sramFileName
        val rootDocument = uriHandler.getUriTreeDocument(target.directoryUri) ?: throw SramLoadException("Cannot create root document: ${target.directoryUri}")
        val creation = ExactNameFileCreation.create(sramFileName, { rootDocument.createFile("application/*", sramFileName) }, { it.name }, { it.delete() })
        return when (creation) {
            is ExactNameFileCreation.Result.Created -> creation.file.uri
            // The provider still sees a .sav of that name that the listing left out, so the real save is there but can't be reached now
            is ExactNameFileCreation.Result.Renamed -> throw RomFolderUnreadableException("The new save was named ${creation.createdName} instead of $sramFileName")
            // Some devices create the file but return null, so check whether it exists.
            ExactNameFileCreation.Result.Failed -> uriHandler.listChildren(rootDocument.uri)?.firstOrNull { it.name == sramFileName }?.uri
                ?: throw SramLoadException("Could not create temporary SRAM file at ${rootDocument.uri}")
        }
    }
}
