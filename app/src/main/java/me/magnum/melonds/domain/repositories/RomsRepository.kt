package me.magnum.melonds.domain.repositories

import android.net.Uri
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.model.RomScanningStatus
import java.util.*
import kotlin.time.Duration

interface RomsRepository {
    fun getRoms(): Flow<List<Rom>>
    fun getRomScanningStatus(): StateFlow<RomScanningStatus>
    suspend fun getRomAtPath(path: String): Rom?
    suspend fun getRomAtUri(uri: Uri): Rom?

    /** Whether the library, as loaded now, has an entry with exactly [uri]. */
    fun hasRomWithUri(uri: Uri): Boolean

    /** The library's entry of [rom] with its newest config, also when a folder change gave its file another URI; null if it has none. */
    suspend fun getLibraryRom(rom: Rom): Rom?

    /** The ones of [roms] whose file is gone, asked of the provider now; a ROM whose folder can't be read is not one of them. */
    suspend fun findMissingRoms(roms: List<Rom>): List<Rom>

    fun updateRomConfig(rom: Rom, romConfig: RomConfig)
    fun setRomLastPlayed(rom: Rom, lastPlayed: Date)

    /** Each call saves the whole library file. */
    fun addRomPlayTime(rom: Rom, playTime: Duration)
    fun rescanRoms()
    fun invalidateRoms()
}
