package me.magnum.melonds.impl.savestates

import android.graphics.Bitmap
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import me.magnum.melonds.common.uridelegates.ChildDocument
import me.magnum.melonds.common.uridelegates.UriHandler
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.repositories.SaveStatesRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.nameWithoutExtension
import me.magnum.melonds.ui.emulator.exceptions.SaveSlotLoadException
import java.util.*

class FileSystemSaveStatesRepository(
    private val settingsRepository: SettingsRepository,
    private val saveStateScreenshotProvider: SaveStateScreenshotProvider,
    private val uriHandler: UriHandler
) : SaveStatesRepository {

    override suspend fun getRomSaveStates(rom: Rom): List<SaveStateSlot> = withContext(Dispatchers.IO) {
        val saveStateDirectoryDocument = getSaveStateDirectoryDocument(rom) ?: return@withContext emptyList()
        val romFileName = getRomFileNameWithoutExtension(rom) ?: return@withContext emptyList()

        val saveStateSlots = Array(9) {
            SaveStateSlot(it, false, null, null)
        }
        listSaveStateDirectory(saveStateDirectoryDocument).forEach {
            val slotNumber = it.name?.let { fileName -> SaveStateFileNames.slotOf(fileName, romFileName, rom.system) }
            if (slotNumber != null) {
                val slot = SaveStateSlot(slotNumber, true, Date(it.lastModified ?: 0), null)
                val screenshotUri = saveStateScreenshotProvider.getRomSaveStateScreenshotUri(rom, slot)
                saveStateSlots[slotNumber] = slot.copy(screenshot = screenshotUri)
            }
        }

        saveStateSlots.toList()
    }

    override suspend fun getRomQuickSaveStateSlot(rom: Rom): SaveStateSlot = withContext(Dispatchers.IO) {
        val quickSaveStateDocument = getRomQuickSaveStateDocument(rom)
        val saveStateExists = quickSaveStateDocument != null
        val lastModified = quickSaveStateDocument?.let { Date(it.lastModified ?: 0) }
        val slot = SaveStateSlot(SaveStateSlot.QUICK_SAVE_SLOT, saveStateExists, lastModified, null)
        val screenshotUri = saveStateScreenshotProvider.getRomSaveStateScreenshotUri(rom, slot)
        slot.copy(screenshot = screenshotUri)
    }

    override suspend fun getRomSaveStateUri(rom: Rom, saveState: SaveStateSlot): Uri = withContext(Dispatchers.IO) {
        val saveStateDirectoryDocument = getSaveStateDirectoryDocument(rom) ?: throw SaveSlotLoadException("Could not create parent directory document")

        val romFileName = getRomFileNameWithoutExtension(rom) ?: throw SaveSlotLoadException("Could not determine ROM file name")
        val saveStateName = SaveStateFileNames.slotFileName(romFileName, rom.system, saveState.slot)
        val saveStateFile = listSaveStateDirectory(saveStateDirectoryDocument).firstOrNull { it.name == saveStateName }

        if (saveStateFile != null) {
            saveStateFile.uri
        } else {
            val creation = ExactNameFileCreation.create(saveStateName, { saveStateDirectoryDocument.createFile("*/*", saveStateName) }, { it.name }, { it.delete() })
            when (creation) {
                is ExactNameFileCreation.Result.Created -> creation.file.uri
                // The provider still sees a state of that name that the listing left out, so it's failed rather than saved as a copy
                is ExactNameFileCreation.Result.Renamed -> throw SaveSlotLoadException("The new save state was named ${creation.createdName} instead of $saveStateName")
                ExactNameFileCreation.Result.Failed -> throw SaveSlotLoadException("Could not create save state file")
            }
        }
    }

    override suspend fun setRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot, screenshot: Bitmap) = withContext(Dispatchers.IO) {
        saveStateScreenshotProvider.saveRomSaveStateScreenshot(rom, saveState, screenshot)
    }

    override suspend fun deleteRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot) = withContext(Dispatchers.IO) {
        saveStateScreenshotProvider.deleteRomSaveStateScreenshot(rom, saveState)
    }

    override suspend fun deleteRomSaveState(rom: Rom, saveState: SaveStateSlot) = withContext(Dispatchers.IO) {
        if (!saveState.exists) {
            return@withContext
        }

        val saveStateDirectoryDocument = getSaveStateDirectoryDocument(rom) ?: throw SaveSlotLoadException("Could not create parent directory document")
        val romFileName = getRomFileNameWithoutExtension(rom) ?: throw SaveSlotLoadException("Could not determine ROM file name")

        val saveStateName = SaveStateFileNames.slotFileName(romFileName, rom.system, saveState.slot)
        val saveStateFile = listSaveStateDirectory(saveStateDirectoryDocument).firstOrNull { it.name == saveStateName }

        saveStateFile?.let { uriHandler.getUriDocument(it.uri)?.delete() }
        saveStateScreenshotProvider.deleteRomSaveStateScreenshot(rom, saveState)
    }

    private fun getRomQuickSaveStateDocument(rom: Rom): ChildDocument? {
        val saveStateDirectoryDocument = getSaveStateDirectoryDocument(rom) ?: return null
        val romFileName = getRomFileNameWithoutExtension(rom) ?: return null

        val quickSaveStateFileName = SaveStateFileNames.slotFileName(romFileName, rom.system, SaveStateSlot.QUICK_SAVE_SLOT)
        return listSaveStateDirectory(saveStateDirectoryDocument).firstOrNull { it.name == quickSaveStateFileName }
    }

    /** One query for the folder's files; a failed listing reads as empty, as listFiles() and findFile() gave. */
    private fun listSaveStateDirectory(directoryDocument: DocumentFile): List<ChildDocument> {
        return uriHandler.listChildren(directoryDocument.uri).orEmpty()
    }

    private fun getSaveStateDirectoryDocument(rom: Rom): DocumentFile? {
        val saveStateDirectoryUri = settingsRepository.getSaveStateDirectory(rom) ?: return null
        return uriHandler.getUriTreeDocument(saveStateDirectoryUri)
    }

    private fun getRomFileNameWithoutExtension(rom: Rom): String? {
        val romDocument = uriHandler.getUriDocument(rom.uri)
        return romDocument?.nameWithoutExtension
    }
}
