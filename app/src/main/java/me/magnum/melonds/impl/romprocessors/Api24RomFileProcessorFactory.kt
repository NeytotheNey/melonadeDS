package me.magnum.melonds.impl.romprocessors

import android.content.Context
import me.magnum.melonds.common.romprocessors.GbaRomFileProcessor
import me.magnum.melonds.common.romprocessors.NdsRomFileProcessor
import me.magnum.melonds.common.romprocessors.RomFileProcessor
import me.magnum.melonds.common.romprocessors.SevenZRomFileProcessor
import me.magnum.melonds.common.romprocessors.ZipRomFileProcessor
import me.magnum.melonds.common.uridelegates.UriHandler
import me.magnum.melonds.impl.roms.GbaRomHashCache
import me.magnum.melonds.impl.roms.NdsRomCache

class Api24RomFileProcessorFactory(
    context: Context,
    uriHandler: UriHandler,
    ndsRomCache: NdsRomCache,
    gbaHashCache: GbaRomHashCache,
) : BaseRomFileProcessorFactory(context) {

    private val prefixProcessorMap: Map<String, RomFileProcessor>

    init {
        val ndsRomFileProcessor = NdsRomFileProcessor(context, uriHandler)
        prefixProcessorMap = mapOf(
            "nds" to ndsRomFileProcessor,
            "dsi" to ndsRomFileProcessor,
            "ids" to ndsRomFileProcessor,
            "gba" to GbaRomFileProcessor(context, uriHandler, gbaHashCache),
            "zip" to ZipRomFileProcessor(context, uriHandler, ndsRomCache, gbaHashCache),
            "7z" to SevenZRomFileProcessor(context, uriHandler, ndsRomCache, gbaHashCache)
        )
    }

    override fun getRomFileProcessorForFileExtension(extension: String): RomFileProcessor? {
        return prefixProcessorMap[extension]
    }
}