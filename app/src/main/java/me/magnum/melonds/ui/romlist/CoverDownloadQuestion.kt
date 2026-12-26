package me.magnum.melonds.ui.romlist

import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import me.magnum.melonds.domain.model.RomScanningStatus
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncScheduler
import javax.inject.Inject
import javax.inject.Singleton

/** The library's question whether to download covers; closed without an answer, it comes back at the next start of the app. */
@Singleton
class CoverDownloadQuestion @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val romsRepository: RomsRepository,
    private val syncScheduler: RomMetadataSyncScheduler,
) {

    private val isClosed = MutableStateFlow(false)

    /** True once there are games to ask about, until the player answers here or in the settings. */
    val shouldAsk: Flow<Boolean> = combine(
        settingsRepository.observeCoverDownloadAnswer(),
        romsRepository.getRoms(),
        romsRepository.getRomScanningStatus(),
        isClosed,
    ) { answer, roms, _, isClosed ->
        // The status as it is now, since the games known from the last start can get here before the start of their scan does
        val isScanning = romsRepository.getRomScanningStatus().value == RomScanningStatus.SCANNING
        answer == null && roms.isNotEmpty() && !isScanning && !isClosed
    }.distinctUntilChanged()

    fun answer(isYes: Boolean) {
        settingsRepository.setCoverDownloadAnswer(isYes)
        syncScheduler.onSourcesChanged()
    }

    fun close() {
        isClosed.value = true
    }
}
