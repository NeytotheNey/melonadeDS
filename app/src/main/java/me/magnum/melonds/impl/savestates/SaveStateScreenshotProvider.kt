package me.magnum.melonds.impl.savestates

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.roms.MovedRomUris
import me.magnum.melonds.utils.moveFolderReplacing
import java.io.ByteArrayOutputStream
import java.io.File

class SaveStateScreenshotProvider(
    private val context: Context,
    private val movedRomUris: MovedRomUris,
) {

    companion object {
        private const val SAVE_STATE_SCREENSHOTS_DIR = "ss_screenshots"
    }

    fun saveRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot, screenshot: Bitmap) {
        // Compressed before the lock, which the main thread can wait for
        val png = ByteArrayOutputStream().also { screenshot.compress(Bitmap.CompressFormat.PNG, 100, it) }.toByteArray()
        synchronized(movedRomUris) {
            getRomSaveStateScreenshotFile(rom, saveState, true)?.writeBytes(png)
        }
    }

    fun getRomSaveStateScreenshotUri(rom: Rom, saveState: SaveStateSlot): Uri? = synchronized(movedRomUris) {
        val screenshotFile = getRomSaveStateScreenshotFile(rom, saveState) ?: return null
        if (screenshotFile.isFile) {
            DocumentFile.fromFile(screenshotFile).uri
        } else {
            null
        }
    }

    fun deleteRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot): Unit = synchronized(movedRomUris) {
        getRomSaveStateScreenshotFile(rom, saveState)?.delete()
    }

    /** Gives the screenshots of [oldRomUri], if any, to the same ROM's new URI, in place of those an earlier ROM left there. */
    fun moveRomScreenshots(oldRomUri: String, newRomUri: String): Unit = synchronized(movedRomUris) {
        if (!moveFolderReplacing(getRomScreenshotsDir(oldRomUri), getRomScreenshotsDir(newRomUri))) {
            DebugLog.warn(DebugLog.TAG, "Could not move the save state screenshots of $oldRomUri")
        }
    }

    private fun getRomSaveStateScreenshotFile(rom: Rom, saveState: SaveStateSlot, createDirectoriesIfNeeded: Boolean = false): File? {
        val romUri = rom.uri.toString()
        // A running game can still hold the URI from before a folder change
        val romDirectory = getRomScreenshotsDir(movedRomUris.getMovedUri(romUri) ?: romUri)

        if (!romDirectory.isDirectory && createDirectoriesIfNeeded && !romDirectory.mkdirs()) {
            return null
        }

        return File(romDirectory, "${saveState.slot}.png")
    }

    private fun getRomScreenshotsDir(romUri: String): File {
        // Uri.hashCode() is the hash of its string, so this names the same folder
        return File(getScreenshotsDir(), romUri.hashCode().toString())
    }

    private fun getScreenshotsDir(): File {
        return File(context.filesDir, SAVE_STATE_SCREENSHOTS_DIR)
    }
}