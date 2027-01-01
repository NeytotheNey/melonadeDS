package me.magnum.melonds.ui.romdetails

import android.net.Uri
import androidx.lifecycle.SavedStateHandle
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onStart
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.emulator.LuaScriptHeader
import me.magnum.melonds.domain.model.emulator.toLuaLayoutChoices
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.model.rom.config.RomGbaSlotConfig
import me.magnum.melonds.domain.model.rom.config.RomLuaScript
import me.magnum.melonds.domain.repositories.ControllerProfilesRepository
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.domain.repositories.RetroAchievementsRepository
import me.magnum.melonds.domain.repositories.RomMetadataRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.lua.LuaScriptDataStore
import me.magnum.melonds.impl.lua.LuaScriptFolderSync
import me.magnum.melonds.impl.lua.LuaScriptStorage
import me.magnum.melonds.impl.roms.GbaExpandGames
import me.magnum.melonds.impl.roms.RomIconProvider
import me.magnum.melonds.impl.emulator.SaveBackup
import me.magnum.melonds.impl.emulator.SaveBackupManager
import me.magnum.melonds.parcelables.RomParcelable
import me.magnum.melonds.ui.romdetails.model.LuaScriptEvent
import me.magnum.melonds.ui.romdetails.model.RomConfigUiState
import me.magnum.melonds.ui.romdetails.model.RomConfigUpdateEvent
import me.magnum.melonds.ui.romdetails.model.RomGbaSlotConfigUiModel
import me.magnum.melonds.ui.romdetails.model.RomModsUiModel
import me.magnum.melonds.ui.romdetails.model.SaveBackupEvent
import me.magnum.melonds.ui.romdetails.model.SaveBackupUiModel
import me.magnum.melonds.ui.romdetails.model.SaveBackupsUiState
import me.magnum.melonds.ui.romlist.RomIcon
import javax.inject.Inject

@HiltViewModel
class RomDetailsViewModel @Inject constructor(
    private val romDetailsUiMapper: RomDetailsUiMapper,
    private val romsRepository: RomsRepository,
    private val settingsRepository: SettingsRepository,
    private val romIconProvider: RomIconProvider,
    private val uriPermissionManager: UriPermissionManager,
    private val retroAchievementsRepository: RetroAchievementsRepository,
    private val luaScriptStorage: LuaScriptStorage,
    private val luaScriptDataStore: LuaScriptDataStore,
    private val romFileProcessorFactory: RomFileProcessorFactory,
    private val layoutsRepository: LayoutsRepository,
    private val controllerProfilesRepository: ControllerProfilesRepository,
    private val saveBackupManager: SaveBackupManager,
    private val gbaExpandGames: GbaExpandGames,
    romMetadataRepository: RomMetadataRepository,
    private val savedStateHandle: SavedStateHandle,
) : ViewModel() {

    private val _rom = MutableStateFlow(savedStateHandle.get<RomParcelable>(RomDetailsActivity.KEY_ROM)!!.rom)
    val rom = _rom.asStateFlow()

    val romMetadata: StateFlow<RomLibraryMetadata?> = combine(_rom, romMetadataRepository.romMetadata) { rom, snapshot -> snapshot.metadataFor(rom) }
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(), null)

    private val _romConfig = MutableStateFlow(_rom.value.config)

    // What the last read of the linked script folder found, or null until it has been read
    private val _luaScriptFolderState = MutableStateFlow<LuaScriptFolderState?>(null)
    // Same rule as EmulatorSession: hardcore only applies while logged in to RetroAchievements
    private val _areLuaScriptsBlockedByHardcore = MutableStateFlow(false)
    private var luaScriptSyncJob: Job? = null
    private var romReloadJob: Job? = null
    // How much each script has saved with melon.storage, by file name
    private val _luaScriptDataSizes = MutableStateFlow<Map<String, Long>>(emptyMap())
    // Where the game's script data is kept (see LuaScriptDataStore.getGameKey), read lazily from the ROM's header
    private var luaDataGameKey: String? = null

    // Buffered until the screen collects it, since a picker result can arrive before that (after the process was killed, for example)
    private val _luaScriptEvent = Channel<LuaScriptEvent>(Channel.UNLIMITED)
    val luaScriptEvent = _luaScriptEvent.receiveAsFlow()

    private val _saveBackups = MutableStateFlow<SaveBackupsUiState>(SaveBackupsUiState.Loading)
    val saveBackups = _saveBackups.asStateFlow()
    // The backups last listed, by file name, for the restore
    private var listedSaveBackups: Map<String, SaveBackup> = emptyMap()
    private var saveBackupsJob: Job? = null
    private var isRestoringSaveBackup = false

    private val _saveBackupEvent = Channel<SaveBackupEvent>(Channel.UNLIMITED)
    val saveBackupEvent = _saveBackupEvent.receiveAsFlow()

    /** [folderUri]: The folder that was read; the rest applies only while the ROM is still linked to it. */
    private data class LuaScriptFolderState(val folderUri: Uri, val isReadable: Boolean, val headers: Map<String, LuaScriptHeader>)

    val romConfigUiState by lazy {
        val uiStateFlow = MutableStateFlow<RomConfigUiState>(RomConfigUiState.Loading)
        viewModelScope.launch {
            // For the scripts' layout options and the wide layout, null until read so the rest doesn't wait for them
            val allLayouts = layoutsRepository.getLayouts(_rom.value.system)
                .map<List<LayoutConfiguration>, List<LayoutConfiguration>?> { it }
                .onStart { emit(null) }
            // For the widescreen section and the profile's name, grouped with the config since combine() takes up to 5 flows
            val romConfigAndWidescreen = combine(
                _romConfig, settingsRepository.getVideoRenderer(), settingsRepository.getDefaultWidescreenAspect(), observeIsExpandKnown(), controllerProfilesRepository.observeProfiles(),
            ) { romConfig, renderer, defaultWideAspect, isExpandKnown, profiles ->
                val modsUiModel = RomModsUiModel(renderer != VideoRenderer.SOFTWARE, defaultWideAspect = defaultWideAspect, isExpandKnown = isExpandKnown)
                Triple(romConfig, modsUiModel, profiles.firstOrNull { it.id == romConfig.controllerProfileId }?.name)
            }
            combine(romConfigAndWidescreen, _luaScriptFolderState, _areLuaScriptsBlockedByHardcore, _luaScriptDataSizes, allLayouts) { (romConfig, widescreen, controllerProfileName), folderState, areLuaScriptsBlocked, dataSizes, layouts ->
                val romConfigUiModel = romDetailsUiMapper.mapRomConfigToUi(romConfig)
                // What was read from the previous folder says nothing about the new one
                val currentFolderState = folderState?.takeIf { it.folderUri == romConfig.mods.luaScriptFolder }
                val romModsUiModel = widescreen.copy(wideLayouts = layouts?.filter { it.isWide })
                val romConfigWithScripts = romConfigUiModel.copy(
                    controllerProfileName = controllerProfileName,
                    luaScripts = romConfigUiModel.luaScripts.copy(
                        isFolderMissing = currentFolderState?.isReadable == false,
                        isFolderEmpty = currentFolderState?.isReadable == true && romConfig.mods.luaScripts.isEmpty(),
                        areScriptsBlockedByHardcore = areLuaScriptsBlocked,
                        headers = currentFolderState?.headers.orEmpty(),
                        dataSizes = dataSizes,
                        layouts = layouts?.toLuaLayoutChoices(),
                    ),
                )
                RomConfigUiState.Ready(romConfigWithScripts, romModsUiModel)
            }.collect {
                uiStateFlow.value = it
            }
        }

        uiStateFlow.asStateFlow()
    }

    // False first, as a ROM seen for the first time is read in full
    private fun observeIsExpandKnown(): Flow<Boolean> = flow {
        emit(false)
        val rom = _rom.value
        if (rom.system == RomSystem.GBA && gbaExpandGames.isKnown(rom)) {
            emit(true)
        }
    }

    /** Reads the hardcore setting again whenever the screen resumes, since it can change in between. */
    fun refreshLuaScriptsHardcoreState() {
        viewModelScope.launch {
            _areLuaScriptsBlockedByHardcore.value = settingsRepository.isRetroAchievementsHardcoreEnabled() && retroAchievementsRepository.isUserAuthenticated()
        }
    }

    fun onRomConfigUpdateEvent(event: RomConfigUpdateEvent) {
        val currentRomConfig = _romConfig.value
        val newRomConfig = when(event) {
            is RomConfigUpdateEvent.RuntimeConsoleUpdate -> currentRomConfig.copy(runtimeConsoleType = event.newRuntimeConsole)
            is RomConfigUpdateEvent.DoubleArm9ClockUpdate -> currentRomConfig.copy(doubleArm9Clock = event.enabled)
            is RomConfigUpdateEvent.RuntimeMicSourceUpdate -> currentRomConfig.copy(runtimeMicSource = event.newRuntimeMicSource)
            is RomConfigUpdateEvent.LayoutUpdate -> currentRomConfig.copy(layoutId = event.newLayoutId)
            is RomConfigUpdateEvent.ControllerProfileUpdate -> currentRomConfig.copy(controllerProfileId = event.newProfileId)
            is RomConfigUpdateEvent.GbaSlotTypeUpdated -> currentRomConfig.let {
                val newGbaSlotConfig = when (event.type) {
                    RomGbaSlotConfigUiModel.Type.None -> RomGbaSlotConfig.None
                    RomGbaSlotConfigUiModel.Type.GbaRom -> RomGbaSlotConfig.GbaRom(null, null)
                    RomGbaSlotConfigUiModel.Type.RumblePak -> RomGbaSlotConfig.RumblePak
                    RomGbaSlotConfigUiModel.Type.MemoryExpansion -> RomGbaSlotConfig.MemoryExpansion
                    RomGbaSlotConfigUiModel.Type.MotionPakHomebrew -> RomGbaSlotConfig.MotionPakHomebrew
                    RomGbaSlotConfigUiModel.Type.MotionPakRetail -> RomGbaSlotConfig.MotionPakRetail
                }
                it.copy(gbaSlotConfig = newGbaSlotConfig)
            }
            // File permissions are taken only when a file is picked, since taking them on every save would throw if a grant was lost
            is RomConfigUpdateEvent.GbaRomPathUpdate -> currentRomConfig.let {
                (currentRomConfig.gbaSlotConfig as? RomGbaSlotConfig.GbaRom)?.let { gbaConfig ->
                    event.gbaRomPath?.let { uri -> uriPermissionManager.persistFilePermissions(uri, Permission.READ) }
                    it.copy(gbaSlotConfig = gbaConfig.copy(romPath = event.gbaRomPath))
                }
            }
            is RomConfigUpdateEvent.GbaSavePathUpdate -> currentRomConfig.let {
                (currentRomConfig.gbaSlotConfig as? RomGbaSlotConfig.GbaRom)?.let { gbaConfig ->
                    event.gbaSavePath?.let { uri -> uriPermissionManager.persistFilePermissions(uri, Permission.READ_WRITE) }
                    it.copy(gbaSlotConfig = gbaConfig.copy(savePath = event.gbaSavePath))
                }
            }
            is RomConfigUpdateEvent.CustomNameUpdate -> currentRomConfig.copy(customName = event.customName)
            is RomConfigUpdateEvent.WideViewWidthUpdate -> {
                val width = event.newWideViewWidth
                currentRomConfig.copy(mods = currentRomConfig.mods.copy(wideViewWidth = width, wideOff = width == null))
            }
            is RomConfigUpdateEvent.WideLayoutUpdate -> currentRomConfig.copy(mods = currentRomConfig.mods.copy(wideLayoutId = event.newWideLayoutId))
            is RomConfigUpdateEvent.WideCameraUpdate -> currentRomConfig.copy(mods = currentRomConfig.mods.copy(wideCamera = event.enabled))
            is RomConfigUpdateEvent.WideCameraMaxWidthUpdate -> currentRomConfig.copy(mods = currentRomConfig.mods.copy(wideCameraMaxWidth = event.maxWidth))
            is RomConfigUpdateEvent.WideCameraReturnToCenterUpdate -> {
                currentRomConfig.copy(mods = currentRomConfig.mods.copy(wideCameraReturnToCenter = event.enabled))
            }
            is RomConfigUpdateEvent.GbaExpandUpdate -> currentRomConfig.copy(mods = currentRomConfig.mods.copy(gbaExpand = event.enabled))
            is RomConfigUpdateEvent.WideCameraZoomOnTextUpdate -> {
                currentRomConfig.copy(mods = currentRomConfig.mods.copy(wideCameraZoomOnText = event.enabled))
            }
            is RomConfigUpdateEvent.LuaScriptToggle -> currentRomConfig.withLuaScripts { luaScripts ->
                luaScripts.map { if (it.fileName == event.fileName) it.copy(enabled = event.enabled) else it }
            }
            is RomConfigUpdateEvent.LuaScriptOptionUpdate -> currentRomConfig.withLuaScripts { luaScripts ->
                luaScripts.map { if (it.fileName == event.fileName) it.copy(options = it.options + (event.key to event.value)) else it }
            }
            is RomConfigUpdateEvent.LuaScriptFolderUpdate -> {
                updateLuaScriptFolder(event.folderUri)
                null
            }
            is RomConfigUpdateEvent.LuaScriptDataClear -> {
                clearLuaScriptData(event.fileName)
                null
            }
            RomConfigUpdateEvent.SaveBackupsShown -> {
                loadSaveBackups()
                null
            }
            is RomConfigUpdateEvent.SaveBackupRestore -> {
                restoreSaveBackup(event.fileName)
                null
            }
        }

        newRomConfig?.let { applyRomConfig(it) }
    }

    /** Reads the ROM again on resume, since the emulator can change its config and a stale write would undo it. */
    fun reloadRom() {
        romReloadJob?.cancel()
        romReloadJob = viewModelScope.launch {
            val repositoryRom = try {
                romsRepository.getLibraryRom(_rom.value)
            } catch (e: Exception) {
                null
            } ?: return@launch

            // A copy, since the repository changes its ROMs in place
            val reloadedRom = repositoryRom.copy()
            if (reloadedRom != _rom.value) {
                _rom.value = reloadedRom
                // Homebrew is keyed by its URI, and the old one can belong to another game after a folder change
                luaDataGameKey = null
                _romConfig.value = reloadedRom.config
                savedStateHandle[RomDetailsActivity.KEY_ROM] = RomParcelable(reloadedRom)
            }
        }
    }

    suspend fun getRomIcon(rom: Rom): RomIcon {
        return toRomIcon(romIconProvider.loadRomIcon(rom))
    }

    /** The icon if the provider has it in memory, without a wait; null when [getRomIcon] must load it. */
    fun getCachedRomIcon(rom: Rom): RomIcon? = romIconProvider.getCachedRomIcon(rom)?.let(::toRomIcon)

    suspend fun getGameTint(rom: Rom): Int = romIconProvider.loadGameTint(rom)

    /** The game's tint if its icon is in memory, without a wait; null when [getGameTint] must load it. */
    fun getCachedGameTint(rom: Rom): Int? = romIconProvider.getCachedGameTint(rom)

    private fun toRomIcon(icon: RomIconProvider.CachedRomIcon): RomIcon {
        return RomIcon(icon.bitmap?.takeUnless { icon.isBlank }, settingsRepository.getRomIconFiltering())
    }

    /** Syncs the script list with the linked folder and reads the scripts' headers and saved-data sizes. */
    fun syncLuaScripts() {
        luaScriptSyncJob?.cancel()
        val pendingRomReload = romReloadJob
        luaScriptSyncJob = viewModelScope.launch {
            // Synced against the newest config, or the sync would save the old one back
            pendingRomReload?.join()
            val folderUri = _romConfig.value.mods.luaScriptFolder
            val (listing, headers) = withContext(Dispatchers.IO) {
                val folderListing = folderUri?.let { luaScriptStorage.listScripts(it) }
                val headers = folderListing?.scripts.orEmpty().mapNotNull { scriptFile ->
                    luaScriptStorage.readHeader(scriptFile)?.let { scriptFile.name to it }
                }.toMap()
                folderListing to headers
            }

            // Applied to the config as it is now, so switches flipped while the folder was read are kept
            val romConfig = _romConfig.value
            if (romConfig.mods.luaScriptFolder != folderUri) {
                return@launch
            }
            // An empty listing with scripts known is taken as a hidden folder, so the screen says it is unreadable
            val scriptFiles = listing?.scripts?.takeUnless { LuaScriptFolderSync.isSuspiciouslyEmpty(romConfig.mods.luaScripts.size, it.map { file -> file.name }) }
            val isListingComplete = listing?.isComplete ?: true
            val syncedScripts = LuaScriptFolderSync.sync(romConfig.mods.luaScripts, folderUri != null, scriptFiles?.map { it.name }, isListingComplete)
            if (syncedScripts != romConfig.mods.luaScripts) {
                applyRomConfig(romConfig.withLuaScripts { syncedScripts })
            }
            // When the folder can't be read, the headers read from it before are kept for as long as the screen is open
            val shownHeaders = if (scriptFiles == null) {
                _luaScriptFolderState.value?.takeIf { it.folderUri == folderUri }?.headers.orEmpty()
            } else {
                headers
            }
            _luaScriptFolderState.value = folderUri?.let { LuaScriptFolderState(it, isReadable = scriptFiles != null, headers = shownHeaders) }
            refreshLuaScriptDataSizes()
        }
    }

    private suspend fun refreshLuaScriptDataSizes() {
        val scriptNames = _romConfig.value.mods.luaScripts.map { it.fileName }
        _luaScriptDataSizes.value = withContext(Dispatchers.IO) {
            // Without a key nothing is shown, rather than the data of a guessed one
            val gameKey = getLuaDataGameKey() ?: return@withContext emptyMap()
            scriptNames.associateWith { luaScriptDataStore.getSize(gameKey, it) }.filterValues { it > 0 }
        }
    }

    private fun clearLuaScriptData(fileName: String) {
        viewModelScope.launch {
            withContext(Dispatchers.IO) {
                getLuaDataGameKey()?.let { luaScriptDataStore.delete(it, fileName) }
            }
            refreshLuaScriptDataSizes()
        }
    }

    /** Same key as the emulator uses, or null if the header cannot be read; call only on an IO thread. */
    private fun getLuaDataGameKey(): String? {
        luaDataGameKey?.let { return it }
        val rom = _rom.value
        val gameCode = try {
            romFileProcessorFactory.getFileRomProcessorForDocument(rom.uri)?.getRomInfo(rom)?.gameCode
        } catch (e: Exception) {
            null
        }
        return LuaScriptDataStore.getGameKey(gameCode, rom.uri.toString())?.also { luaDataGameKey = it }
    }

    private fun loadSaveBackups() {
        saveBackupsJob?.cancel()
        _saveBackups.value = SaveBackupsUiState.Loading
        saveBackupsJob = viewModelScope.launch {
            val rom = _rom.value
            val result = withContext(Dispatchers.IO) { saveBackupManager.listBackups(rom) }
            _saveBackups.value = when (result) {
                is SaveBackupManager.ListResult.Found -> {
                    listedSaveBackups = result.backups.associateBy { it.fileName }
                    SaveBackupsUiState.Ready(result.backups.map { SaveBackupUiModel(it.fileName, it.time, it.size) })
                }
                SaveBackupManager.ListResult.Failed -> SaveBackupsUiState.Failed
            }
        }
    }

    private fun restoreSaveBackup(fileName: String) {
        val backup = listedSaveBackups[fileName] ?: return
        if (isRestoringSaveBackup) {
            return
        }
        isRestoringSaveBackup = true
        val rom = _rom.value
        viewModelScope.launch {
            // Finished even if the screen closes meanwhile, so the result is always the whole restore or none of it
            val result = withContext(NonCancellable + Dispatchers.IO) { saveBackupManager.restoreBackup(rom, backup) }
            isRestoringSaveBackup = false
            val event = when (result) {
                SaveBackupManager.RestoreResult.RESTORED -> SaveBackupEvent.RESTORED
                SaveBackupManager.RestoreResult.GAME_RUNNING -> SaveBackupEvent.GAME_RUNNING
                SaveBackupManager.RestoreResult.BACKUP_FAILED -> SaveBackupEvent.BACKUP_FAILED
                SaveBackupManager.RestoreResult.FAILED -> SaveBackupEvent.FAILED
            }
            _saveBackupEvent.trySend(event)
        }
    }

    private fun updateLuaScriptFolder(newFolderUri: Uri?) {
        val oldFolderUri = _romConfig.value.mods.luaScriptFolder
        if (newFolderUri == oldFolderUri) {
            // Picking the same folder again keeps the switches, and reading it again clears the "can't find the folder" state
            if (newFolderUri != null && !takeLuaScriptFolderPermission(newFolderUri)) {
                _luaScriptEvent.trySend(LuaScriptEvent.FolderPickFailed)
                return
            }
            syncLuaScripts()
            return
        }

        if (newFolderUri != null && !takeLuaScriptFolderPermission(newFolderUri)) {
            _luaScriptEvent.trySend(LuaScriptEvent.FolderPickFailed)
            return
        }

        // The switches were for the old folder's scripts, so the list starts over
        val currentRomConfig = _romConfig.value
        applyRomConfig(currentRomConfig.copy(mods = currentRomConfig.mods.copy(luaScriptFolder = newFolderUri, luaScripts = emptyList())))
        oldFolderUri?.let { releaseLuaScriptFolderPermission(it) }
        syncLuaScripts()
    }

    private fun takeLuaScriptFolderPermission(folderUri: Uri): Boolean {
        return try {
            uriPermissionManager.persistDirectoryPermissions(folderUri, Permission.READ)
            true
        } catch (e: SecurityException) {
            false
        }
    }

    /** Releases the read permission of an unlinked folder unless another game or an app folder still uses it. */
    private fun releaseLuaScriptFolderPermission(folderUri: Uri) {
        val currentRom = _rom.value
        viewModelScope.launch {
            // Finished even if the screen is closed meanwhile, or the permission would never be given back
            withContext(NonCancellable + Dispatchers.IO) {
                val isFolderStillUsed = try {
                    val isUsedByOtherRom = romsRepository.getRoms().first().any {
                        !it.hasSameFileAsRom(currentRom) && it.config.mods.luaScriptFolder == folderUri
                    }
                    isUsedByOtherRom || folderUri in getAppFolders()
                } catch (e: Exception) {
                    // When in doubt the permission is kept, since releasing one in use breaks that folder
                    true
                }
                if (!isFolderStillUsed) {
                    uriPermissionManager.releaseDirectoryPermissions(folderUri, Permission.READ)
                }
            }
        }
    }

    private fun getAppFolders(): List<Uri> {
        return settingsRepository.getRomSearchDirectories().toList() + listOfNotNull(
            settingsRepository.getDsBiosDirectory(),
            settingsRepository.getDsiBiosDirectory(),
            settingsRepository.getSaveFileDirectory(),
            settingsRepository.getPerformanceLogDirectory(),
        )
    }

    private fun RomConfig.withLuaScripts(update: (List<RomLuaScript>) -> List<RomLuaScript>): RomConfig {
        return copy(mods = mods.copy(luaScripts = update(mods.luaScripts)))
    }

    private fun applyRomConfig(newConfig: RomConfig) {
        _romConfig.value = newConfig
        _rom.update { it.copy(config = newConfig) }
        // Otherwise the ROM comes back from the intent after process death and a folder linked before would look never linked
        savedStateHandle[RomDetailsActivity.KEY_ROM] = RomParcelable(_rom.value)
        saveRomConfig(newConfig)
    }

    private fun saveRomConfig(newConfig: RomConfig) {
        romsRepository.updateRomConfig(_rom.value, newConfig)
    }
}
