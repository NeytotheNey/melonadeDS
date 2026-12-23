package me.magnum.melonds.impl.roms.processors

import android.graphics.Bitmap
import android.net.Uri
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.rom.Rom
import java.io.InputStream

interface RomFileProcessor {
    fun getRomFromUri(romUri: Uri, parentUri: Uri?): Rom?
    fun getRomIcon(rom: Rom): Bitmap?
    fun getRomInfo(rom: Rom): RomInfo?
    suspend fun getRealRomUri(rom: Rom): Uri?

    /** Runs [read] on the ROM's own content, out of its archive if it is in one; null when it can't be opened, and what a read throws goes to the caller. */
    fun <T : Any> readRom(rom: Rom, read: (InputStream) -> T): T?
}