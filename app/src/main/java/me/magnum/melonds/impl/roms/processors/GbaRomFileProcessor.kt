package me.magnum.melonds.impl.roms.processors

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.extensions.nameWithoutExtension
import me.magnum.melonds.impl.roms.GbaRomHashCache
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.roms.GbaRomHash
import me.magnum.melonds.impl.roms.GbaRomHeader
import java.io.InputStream

class GbaRomFileProcessor(private val context: Context, private val uriHandler: UriHandler, private val hashCache: GbaRomHashCache) : RomFileProcessor {

    override fun getRomFromUri(romUri: Uri, parentUri: Uri?): Rom? {
        return try {
            val romDocument = uriHandler.getUriDocument(romUri)
            val metadata = context.contentResolver.openInputStream(romUri)?.use { stream ->
                GbaRomHeader.getRomMetadata(stream) { rom -> hashCache.getOrCompute(romUri, romDocument) { GbaRomHash.compute(rom) } }
            } ?: return null
            Rom(
                // The header title is 12 upper-case characters, and a ROM hack keeps its base game's, so the file name says more
                name = romDocument?.nameWithoutExtension?.ifBlank { null } ?: metadata.romTitle,
                developerName = metadata.developerName,
                fileName = romDocument?.name ?: "",
                uri = romUri,
                parentTreeUri = parentUri,
                config = RomConfig.default(),
                lastPlayed = null,
                isDsiWareTitle = false,
                retroAchievementsHash = metadata.retroAchievementsHash,
                system = RomSystem.GBA,
            )
        } catch (e: Exception) {
            DebugLog.warn(DebugLog.TAG, "Could not read the GBA ROM $romUri", e)
            null
        }
    }

    override fun getRomIcon(rom: Rom): Bitmap? {
        return null
    }

    override fun getRomInfo(rom: Rom): RomInfo? {
        return try {
            context.contentResolver.openInputStream(rom.uri)?.use { GbaRomHeader.getRomInfo(rom, it) }
        } catch (e: Exception) {
            DebugLog.warn(DebugLog.TAG, "Could not read the GBA ROM header of ${rom.uri}", e)
            null
        }
    }

    override suspend fun getRealRomUri(rom: Rom): Uri {
        return rom.uri
    }

    override fun <T : Any> readRom(rom: Rom, read: (InputStream) -> T): T? {
        return context.contentResolver.openInputStream(rom.uri)?.use(read)
    }
}
