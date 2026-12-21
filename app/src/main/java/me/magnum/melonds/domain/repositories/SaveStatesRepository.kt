package me.magnum.melonds.domain.repositories

import android.graphics.Bitmap
import android.net.Uri
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.SaveStateSlot

interface SaveStatesRepository {
    suspend fun getRomSaveStates(rom: Rom): List<SaveStateSlot>
    suspend fun getRomQuickSaveStateSlot(rom: Rom): SaveStateSlot
    suspend fun getRomSaveStateUri(rom: Rom, saveState: SaveStateSlot): Uri
    suspend fun setRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot, screenshot: Bitmap)
    suspend fun deleteRomSaveStateScreenshot(rom: Rom, saveState: SaveStateSlot)
    suspend fun deleteRomSaveState(rom: Rom, saveState: SaveStateSlot)
}
