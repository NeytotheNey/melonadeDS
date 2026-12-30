package me.magnum.melonds.ui.romlist

import android.net.Uri
import android.util.Log
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import java.text.Normalizer
import javax.inject.Inject
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.FlowPreview
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.debounce
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.emptyFlow
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.flow.launchIn
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onEach
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.common.DirectoryAccessValidator
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.RomScanningStatus
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.domain.repositories.RomMetadataRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SaveStatesRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.roms.RomIconProvider
import me.magnum.melonds.utils.EventSharedFlow
import me.magnum.melonds.utils.SubjectSharedFlow
import me.magnum.rcheevosapi.RAWebApiKeyStore

private const val TAG = "RomListViewModel"

// A start without any stored metadata must not keep the games back for longer
private const val FIRST_METADATA_WAIT_MS = 1000L

private val COMBINING_MARKS_PATTERN = Regex("\\p{Mn}+")

/** [text] without accents, as the library search compares names; other scripts stay, so their titles can be found. */
internal fun normalizeForSearch(text: String): String {
    return Normalizer.normalize(text, Normalizer.Form.NFD).replace(COMBINING_MARKS_PATTERN, "")
}

/** How many of a game's save state slots, the quick one included, hold a state. */
data class SavedSlots(val saved: Int, val total: Int) {
    companion object {
        /** The slots every game has. */
        const val SLOTS = 9
    }
}

@OptIn(ExperimentalCoroutinesApi::class, FlowPreview::class)
@HiltViewModel
class RomListViewModel @Inject constructor(
    private val romsRepository: RomsRepository,
    private val settingsRepository: SettingsRepository,
    private val romIconProvider: RomIconProvider,
    private val uriPermissionManager: UriPermissionManager,
    private val directoryAccessValidator: DirectoryAccessValidator,
    private val raWebApiKeyStore: RAWebApiKeyStore,
    private val saveStatesRepository: SaveStatesRepository,
    romMetadataRepository: RomMetadataRepository,
) : ViewModel() {

    private val _searchQuery = MutableStateFlow("")
    private val _sortingMode = MutableStateFlow(settingsRepository.getRomSortingMode())
    private val _sortingOrder = MutableStateFlow(settingsRepository.getRomSortingOrder())
    val sortingMode = _sortingMode.asStateFlow()
    val sortingOrder = _sortingOrder.asStateFlow()

    private val _hasSearchDirectories = SubjectSharedFlow<Boolean>()
    val hasSearchDirectories: Flow<Boolean> = _hasSearchDirectories

    private val _invalidDirectoryAccessEvent = EventSharedFlow<Unit>()
    val invalidDirectoryAccessEvent: Flow<Unit> = _invalidDirectoryAccessEvent

    private val _roms = MutableStateFlow<List<Rom>?>(null)
    val roms = _roms.asStateFlow()

    val viewMode: StateFlow<RomListViewMode> = settingsRepository.observeRomListViewMode()
        .stateIn(viewModelScope, SharingStarted.Eagerly, settingsRepository.getRomListViewMode())

    val romScanningStatus = romsRepository.getRomScanningStatus()

    val romMetadata = romMetadataRepository.romMetadata

    init {
        viewModelScope.launch {
            settingsRepository.observeRomSearchDirectories()
                .distinctUntilChanged()
                .collect { directories ->
                    _hasSearchDirectories.tryEmit(directories.isNotEmpty())
                }
        }

        // A scan is when a file without an icon may have changed, so its next request reads it again
        romScanningStatus.onEach { status ->
            if (status == RomScanningStatus.NOT_SCANNING) {
                romIconProvider.forgetMissingIcons()
            }
        }.launchIn(viewModelScope)

        val foundRoms = combine(romsRepository.getRoms(), _searchQuery) { roms, query ->
            if (query.isEmpty()) {
                roms
            } else {
                withContext(Dispatchers.Default) {
                    roms.filter { rom ->
                        if (!isActive) {
                            return@withContext emptyList()
                        }

                        // The name the row shows, without the RetroAchievements title, which another repository has
                        val normalizedName = normalizeForSearch(rom.config.customName ?: rom.name)
                        val normalizedPath = normalizeForSearch(rom.fileName)

                        normalizedName.contains(query, true) || normalizedPath.contains(query, true)
                    }
                }
            }
        }.stateIn(viewModelScope, SharingStarted.Eagerly, null).filterNotNull()

        _sortingMode.flatMapLatest { sortingMode ->
            when (sortingMode) {
                SortingMode.ALPHABETICALLY -> combine(romsWithTitles(foundRoms), _sortingOrder) { roms, sortingOrder -> roms.sortedByTitle(sortingOrder) }
                SortingMode.RECENTLY_PLAYED -> combine(foundRoms, _sortingOrder) { roms, sortingOrder -> roms.sortedWith(buildRecentlyPlayedRomComparator(sortingOrder)) }
            }
        }.onEach { _roms.value = it }.launchIn(viewModelScope)
    }

    /** The [roms] with their places by the titles the library shows, again only when a title or a ROM changed. */
    private fun romsWithTitles(roms: Flow<List<Rom>>): Flow<List<Pair<Rom, TitlePlace>>> {
        // Only while the library is on the screen, as no database work may run during a game
        val metadata = _roms.subscriptionCount.map { it > 0 }.distinctUntilChanged()
            .flatMapLatest { isShown -> if (isShown) romMetadata else emptyFlow() }
            // The titles stored on the device come a moment after the start, and the games would change places then
            .debounce { if (it === RomMetadataSnapshot.EMPTY) FIRST_METADATA_WAIT_MS else 0L }
        return combine(roms, metadata) { romList, snapshot -> romList.map { it to snapshot.metadataFor(it).displayTitle(it) } }
            .distinctUntilChanged()
            .map { titled -> titled.map { (rom, title) -> rom to TitlePlace(title, rom.uri.toString()) } }
            .flowOn(Dispatchers.Default)
    }

    fun hasRetroAchievementsWebApiKey(): Boolean {
        return raWebApiKeyStore.getApiKey() != null
    }

    fun refreshRoms() {
        romsRepository.rescanRoms()
    }

    fun setRomSearchQuery(query: String?) {
        _searchQuery.tryEmit(normalizeForSearch(query ?: ""))
    }

    fun setRomSorting(sortingMode: SortingMode) {
        if (sortingMode == _sortingMode.value) {
            val newSortingOrder = if (_sortingOrder.value == SortingOrder.ASCENDING)
                SortingOrder.DESCENDING
            else
                SortingOrder.ASCENDING

            settingsRepository.setRomSortingOrder(newSortingOrder)
            _sortingOrder.value = newSortingOrder
        } else {
            settingsRepository.setRomSortingMode(sortingMode)
            settingsRepository.setRomSortingOrder(sortingMode.defaultOrder)

            _sortingMode.value = sortingMode
            _sortingOrder.value = sortingMode.defaultOrder
        }
    }

    fun addRomSearchDirectory(directoryUri: Uri) {
        val accessValidationResult = directoryAccessValidator.getDirectoryAccessForPermission(directoryUri, Permission.READ_WRITE)

        if (accessValidationResult == DirectoryAccessValidator.DirectoryAccessResult.OK) {
            uriPermissionManager.persistDirectoryPermissions(directoryUri, Permission.READ_WRITE)
            settingsRepository.addRomSearchDirectory(directoryUri)
        } else {
            _invalidDirectoryAccessEvent.tryEmit(Unit)
        }
    }

    fun setRomListViewMode(viewMode: RomListViewMode) {
        settingsRepository.setRomListViewMode(viewMode)
    }

    suspend fun getRomIcon(rom: Rom): RomIcon {
        return toRomIcon(romIconProvider.loadRomIcon(rom))
    }

    /** The icon if the provider has it in memory, without a wait; null when [getRomIcon] must load it. */
    fun getCachedRomIcon(rom: Rom): RomIcon? {
        return romIconProvider.getCachedRomIcon(rom)?.let(::toRomIcon)
    }

    /** The game's tint if its icon is in memory, without a wait; null when [getGameTint] must load it. */
    fun getCachedGameTint(rom: Rom): Int? = romIconProvider.getCachedGameTint(rom)

    suspend fun getGameTint(rom: Rom): Int = romIconProvider.loadGameTint(rom)

    /** Counts the game's saved slots off the main thread; null when its folder can't be found or read. */
    suspend fun getSavedSlots(rom: Rom): SavedSlots? {
        return try {
            saveStatesRepository.getRomSaveStates(rom).takeIf { it.isNotEmpty() }?.let { slots -> SavedSlots(slots.count { it.exists }, slots.size) }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Log.w(TAG, "Could not count the save states", e)
            null
        }
    }

    private fun toRomIcon(icon: RomIconProvider.CachedRomIcon): RomIcon {
        return RomIcon(icon.bitmap?.takeUnless { icon.isBlank }, settingsRepository.getRomIconFiltering())
    }

    private fun buildRecentlyPlayedRomComparator(sortingOrder: SortingOrder): Comparator<Rom> {
        return if (sortingOrder == SortingOrder.ASCENDING) {
            Comparator { o1: Rom, o2: Rom ->
                when {
                    o1.lastPlayed == null && o2.lastPlayed == null -> o1.name.compareTo(o2.name)
                    o1.lastPlayed == null -> -1
                    o2.lastPlayed == null -> 1
                    else -> o1.lastPlayed!!.compareTo(o2.lastPlayed)
                }
            }
        } else {
            Comparator { o1: Rom, o2: Rom ->
                when {
                    o1.lastPlayed == null && o2.lastPlayed == null -> o1.name.compareTo(o2.name)
                    o2.lastPlayed == null -> -1
                    o1.lastPlayed == null -> 1
                    else -> o2.lastPlayed!!.compareTo(o1.lastPlayed)
                }
            }
        }
    }
}