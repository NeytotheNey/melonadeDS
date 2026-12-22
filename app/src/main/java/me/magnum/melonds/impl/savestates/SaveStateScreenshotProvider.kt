package me.magnum.melonds.impl.savestates

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.impl.diagnostics.DebugLog
import java.io.File

class SaveStateScreenshotProvider(
    private val context: Context,
) {

    companion object {
        private const val SAVE_STATE_SCREENSHOTS_DIR = "ss_screenshots"
    }

    fun saveRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot, screenshot: Bitmap) {
        val screenshotFile = getRomSaveStateScreenshotFile(rom, saveState, true) ?: return
        screenshotFile.outputStream().use {
            screenshot.compress(Bitmap.CompressFormat.PNG, 100, it)
        }
    }

    fun getRomSaveStateScreenshotUri(rom: Rom, saveState: SaveStateSlot): Uri? {
        val screenshotFile = getRomSaveStateScreenshotFile(rom, saveState) ?: return null
        return if (screenshotFile.isFile) {
            DocumentFile.fromFile(screenshotFile).uri
        } else {
            null
        }
    }

    fun deleteRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot) {
        getRomSaveStateScreenshotFile(rom, saveState)?.delete()
    }

    /** Gives the screenshots of [oldRomUri] to the same ROM's new URI, unless that has some already. */
    fun moveRomScreenshots(oldRomUri: Uri, newRomUri: Uri) {
        val oldDirectory = getRomScreenshotsDir(oldRomUri)
        val newDirectory = getRomScreenshotsDir(newRomUri)
        if (oldDirectory.isDirectory && !newDirectory.exists() && !oldDirectory.renameTo(newDirectory)) {
            DebugLog.warn(DebugLog.TAG, "Could not move the save state screenshots of $oldRomUri")
        }
    }

    private fun getRomSaveStateScreenshotFile(rom: Rom, saveState: SaveStateSlot, createDirectoriesIfNeeded: Boolean = false): File? {
        val romDirectory = getRomScreenshotsDir(rom.uri)

        if (!romDirectory.isDirectory && createDirectoriesIfNeeded && !romDirectory.mkdirs()) {
            return null
        }

        return File(romDirectory, "${saveState.slot}.png")
    }

    private fun getRomScreenshotsDir(romUri: Uri): File {
        return File(getScreenshotsDir(), romUri.hashCode().toString())
    }

    private fun getScreenshotsDir(): File {
        return File(context.filesDir, SAVE_STATE_SCREENSHOTS_DIR)
    }
}