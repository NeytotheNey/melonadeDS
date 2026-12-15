package me.magnum.melonds.ui.cheats

import android.content.Context
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import androidx.lifecycle.SavedStateHandle
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import dagger.hilt.android.qualifiers.ApplicationContext
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.Job
import kotlinx.coroutines.async
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onStart
import kotlinx.coroutines.flow.receiveAsFlow
import kotlinx.coroutines.flow.shareIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.common.suspendRunCatching
import me.magnum.melonds.database.entities.CheatDatabaseEntity
import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.CheatFolder
import me.magnum.melonds.domain.model.CheatInFolder
import me.magnum.melonds.domain.model.Game
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.CheatsRepository
import me.magnum.melonds.extensions.nameWithoutExtension
import me.magnum.melonds.extensions.removeFirst
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.parcelables.RomInfoParcelable
import me.magnum.melonds.parcelables.cheat.CheatFolderParcelable
import me.magnum.melonds.parcelables.cheat.CheatParcelable
import me.magnum.melonds.parcelables.cheat.GameParcelable
import me.magnum.melonds.ui.cheats.model.CheatFileImportResult
import me.magnum.melonds.ui.cheats.model.CheatSubmissionForm
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState
import me.magnum.melonds.ui.cheats.model.DeletedCheat
import me.magnum.melonds.ui.cheats.model.OpenScreenEvent
import me.magnum.melonds.utils.GbaCheatFileParser
import javax.inject.Inject

@OptIn(ExperimentalCoroutinesApi::class)
@HiltViewModel
class CheatsViewModel @Inject constructor(
    @ApplicationContext private val context: Context,
    private val cheatsRepository: CheatsRepository,
    private val savedStateHandle: SavedStateHandle
) : ViewModel() {

    companion object {
        const val KEY_MODIFIED_CHEATS = "modified_cheats"
        const val KEY_SELECTED_GAME = "selected_game"
        const val KEY_SELECTED_FOLDER = "selected_folder"
    }

    private val romInfo = savedStateHandle.get<RomInfoParcelable>(CheatsActivity.KEY_ROM_INFO)?.toRomInfo()
    // The cheat form takes GBA codes for a GBA game
    val isGbaGame = romInfo?.system == RomSystem.GBA
    private val modifiedCheatSet = MutableStateFlow(savedStateHandle.get<List<CheatParcelable>>(KEY_MODIFIED_CHEATS).orEmpty().map { it.toCheat() })
    private val deletedCheats = mutableListOf<DeletedCheat>()
    private val deletedFolders = mutableListOf<DeletedFolder>()
    // Deletes and Undo restores still running. Closing the screen cancels viewModelScope, so the close waits for them
    private val runningCheatWrites = mutableListOf<Job>()
    // The newest delete or Undo restore of each cheat and folder ID. A restore waits for its delete, so while this job runs, the
    // row's writes are not done: it still shows while its delete waits, and a delete tapped then could finish in either order
    private val cheatWrites = mutableMapOf<Long, Job>()
    private val folderWrites = mutableMapOf<Long, Job>()
    private val gbaImportMutex = Mutex()

    private val selectedGame = savedStateHandle.getStateFlow<GameParcelable?>(KEY_SELECTED_GAME, null).map { it?.toGame() }
    private val selectedCheatFolder = savedStateHandle.getStateFlow<CheatFolderParcelable?>(KEY_SELECTED_FOLDER, null).map { it?.toCheatFolder() }

    val games by lazy {
        flow {
            emit(CheatsScreenUiState.Loading())
            val games = cheatsRepository.getGames()
            emit(CheatsScreenUiState.Ready(games))
        }.shareIn(viewModelScope, started = SharingStarted.WhileSubscribed(stopTimeoutMillis = 1000L), replay = 1)
    }

    val folders by lazy {
        selectedGame.flatMapLatest {
            flow {
                if (it == null) {
                    // No game is selected. Try to load it based on the ROM info
                    if (romInfo == null) {
                        // Should never happen
                        emit(CheatsScreenUiState.Ready(emptyList()))
                    } else {
                        emit(CheatsScreenUiState.Loading())
                        val game = cheatsRepository.findGameForRom(romInfo)
                        if (game != null) {
                            // This will reset the flow and will load the folders for this game
                            savedStateHandle[KEY_SELECTED_GAME] = GameParcelable.fromGame(game)
                        } else {
                            emit(CheatsScreenUiState.Ready(emptyList()))
                        }
                    }
                } else {
                    emit(CheatsScreenUiState.Loading())
                    cheatsRepository.getAllGameCheats(it)
                        .map { CheatsScreenUiState.Ready(it) }
                        .collect(this)
                }
            }
        }.shareIn(viewModelScope, started = SharingStarted.WhileSubscribed(stopTimeoutMillis = 1000L), replay = 1)
    }

    val folderCheats by lazy {
        selectedCheatFolder.filterNotNull()
            .flatMapLatest { cheatsRepository.getFolderCheats(it) }
            .flatMapLatest { cheats ->
                modifiedCheatSet.map { modifiedCheats ->
                    val cheats = cheats.toMutableList()
                    modifiedCheats.forEach { cheat ->
                        val originalCheatIndex = cheats.indexOfFirst { it.id == cheat.id }
                        if (originalCheatIndex >= 0) {
                            cheats[originalCheatIndex] = cheat
                        }
                    }

                    CheatsScreenUiState.Ready(cheats as List<Cheat>)
                }
            }.shareIn(viewModelScope, started = SharingStarted.WhileSubscribed(stopTimeoutMillis = 1000L), replay = 1)
    }

    val selectedGameCheats: SharedFlow<CheatsScreenUiState<List<CheatInFolder>>> by lazy {
        selectedGame.flatMapLatest {
            if (it == null) {
                flowOf(emptyList())
            } else {
                cheatsRepository.getAllGameCheats(it)
            }
        }.flatMapLatest { allGameCheats ->
            // Enabled cheats when the user entered the screen
            val gameCheats = allGameCheats.flatMap { folder ->
                folder.cheats.filter { it.enabled }.map { CheatInFolder(it, folder.name) }
            }.toMutableList()

            // Merge initially enabled cheats with latest changes
            modifiedCheatSet.value.forEach { cheat ->
                val originalCheatIndex = gameCheats.indexOfFirst { it.cheat.id == cheat.id }
                if (originalCheatIndex >= 0) {
                    if (cheat.enabled) {
                        gameCheats[originalCheatIndex] = CheatInFolder(cheat, gameCheats[originalCheatIndex].folderName)
                    } else {
                        gameCheats.removeAt(originalCheatIndex)
                    }
                } else if (cheat.enabled) {
                    val folder = allGameCheats.firstOrNull { it.cheats.any { it.id == cheat.id } }
                    if (folder != null) {
                        gameCheats.add(CheatInFolder(cheat, folder.name))
                    }
                }
            }

            // Update cheats as they are modified. Skip first event since we already have the up-to-date list at this point
            modifiedCheatSet.drop(1).map {
                it.forEach { cheat ->
                    val originalCheatIndex = gameCheats.indexOfFirst { it.cheat.id == cheat.id }
                    if (originalCheatIndex >= 0) {
                        gameCheats[originalCheatIndex] = CheatInFolder(cheat, gameCheats[originalCheatIndex].folderName)
                    }
                }
                CheatsScreenUiState.Ready(gameCheats.toList())
            }.onStart { emit(CheatsScreenUiState.Ready(gameCheats.toList())) }
        }.shareIn(viewModelScope, started = SharingStarted.WhileSubscribed(), replay = 1)
    }

    private val _openGamesEvent = Channel<OpenScreenEvent>(Channel.CONFLATED)
    val openGamesEvent = _openGamesEvent.receiveAsFlow()

    private val _openFoldersEvent = Channel<OpenScreenEvent>(Channel.CONFLATED)
    val openFoldersEvent = _openFoldersEvent.receiveAsFlow()

    private val _openCheatsEvent = Channel<OpenScreenEvent>(Channel.CONFLATED)
    val openCheatsEvent = _openCheatsEvent.receiveAsFlow()

    private val _openEnabledCheatsEvent = Channel<Unit>(Channel.CONFLATED)
    val openEnabledCheatsEvent = _openEnabledCheatsEvent.receiveAsFlow()

    private val _committingCheatsChangesState = MutableStateFlow(false)
    val committingCheatsChangesState = _committingCheatsChangesState.asStateFlow()

    private val _cheatChangesCommittedEvent = Channel<Boolean>(Channel.CONFLATED)
    val cheatChangesCommittedEvent = _cheatChangesCommittedEvent.receiveAsFlow()

    private val _cheatFileImportEvent = Channel<CheatFileImportResult>(Channel.CONFLATED)
    val cheatFileImportEvent = _cheatFileImportEvent.receiveAsFlow()

    fun setSelectedGame(game: Game) {
        savedStateHandle[KEY_SELECTED_GAME] = GameParcelable.fromGame(game)
        _openFoldersEvent.trySend(OpenScreenEvent(game.name))
    }

    fun setSelectedFolder(folder: CheatFolder) {
        savedStateHandle[KEY_SELECTED_FOLDER] = CheatFolderParcelable.fromCheatFolder(folder)
        _openCheatsEvent.trySend(OpenScreenEvent(folder.name))
    }

    fun addFolder(folderName: String) {
        if (folderName.isBlank()) return

        val selectedGame = savedStateHandle.get<GameParcelable>(KEY_SELECTED_GAME)?.toGame()

        viewModelScope.launch {
            val folderGame = if (selectedGame != null) {
                selectedGame
            } else {
                if (romInfo == null) {
                    // Should never happen
                    return@launch
                } else {
                    // A game needs to be created to be associated with the folder
                    val newGame = Game(
                        id = null,
                        name = romInfo.gameName,
                        gameCode = romInfo.gameCode,
                        gameChecksum = romInfo.headerChecksumString(),
                        cheats = emptyList()
                    )
                    cheatsRepository.addGameCheats(newGame)
                }
            }

            cheatsRepository.addCheatFolder(folderName, folderGame)
            if (selectedGame == null) {
                // Update selected game with the new one
                savedStateHandle[KEY_SELECTED_GAME] = GameParcelable.fromGame(folderGame)
            }
        }
    }

    /** Adds the cheats of a GBA cheat file, all off, in a new custom folder named after the file. */
    fun importGbaCheatFile(uri: Uri) {
        val romInfo = romInfo?.takeIf { isGbaGame } ?: return

        viewModelScope.launch {
            val result = suspendRunCatching { importGbaCheatFile(romInfo, uri) }.getOrElse {
                DebugLog.warn(DebugLog.TAG, "Could not import the GBA cheat file", it)
                CheatFileImportResult.ReadFailed
            }
            _cheatFileImportEvent.trySend(result)
        }
    }

    private suspend fun importGbaCheatFile(romInfo: RomInfo, uri: Uri): CheatFileImportResult {
        val fileRead = withContext(Dispatchers.IO) {
            val input = context.contentResolver.openInputStream(uri) ?: return@withContext null
            val bytes = input.use { GbaCheatFileParser.readBounded(it) }
            val parseResult = if (bytes == null) GbaCheatFileParser.Result.TooLarge else GbaCheatFileParser.parse(bytes)
            DocumentFile.fromSingleUri(context, uri)?.nameWithoutExtension to parseResult
        } ?: return CheatFileImportResult.ReadFailed
        val (fileName, parseResult) = fileRead
        val fileCheats = when (parseResult) {
            GbaCheatFileParser.Result.Empty -> return CheatFileImportResult.Empty
            GbaCheatFileParser.Result.Unsupported -> return CheatFileImportResult.Unsupported
            GbaCheatFileParser.Result.TooLarge -> return CheatFileImportResult.TooLarge
            is GbaCheatFileParser.Result.Cheats -> parseResult
        }
        if (fileCheats.cheats.isEmpty()) {
            return CheatFileImportResult.Imported(0, fileCheats.skipped)
        }

        val folderName = fileName?.takeIf { it.isNotBlank() } ?: context.getString(R.string.gba_cheat_file_folder)
        val unnamedCheat = context.getString(R.string.gba_cheat_unnamed)
        val cheats = fileCheats.cheats.map {
            Cheat(null, CheatDatabaseEntity.CUSTOM_CHEATS_DATABASE_ID, it.name ?: unnamedCheat, null, it.code, enabled = false)
        }
        val gameWithFolder = Game(
            id = null,
            name = romInfo.gameName,
            gameCode = romInfo.gameCode,
            gameChecksum = romInfo.headerChecksumString(),
            cheats = listOf(CheatFolder(null, folderName, cheats)),
        )
        // The lock keeps a second import from passing the folder check before the first one writes its folder
        val game = gbaImportMutex.withLock {
            val existingGame = cheatsRepository.findGameForRom(romInfo)
            // A second import of the same file would double every cheat
            if (existingGame != null && cheatsRepository.getAllGameCheats(existingGame).first().any { it.name == folderName }) {
                return CheatFileImportResult.FolderExists(folderName)
            }
            // Adds the game row only when it is missing, and the folder next to the existing ones
            cheatsRepository.addGameCheats(gameWithFolder)
        }
        if (savedStateHandle.get<GameParcelable>(KEY_SELECTED_GAME) == null) {
            savedStateHandle[KEY_SELECTED_GAME] = GameParcelable.fromGame(game)
        }
        return CheatFileImportResult.Imported(cheats.size, fileCheats.skipped)
    }

    fun toggleCheat(cheat: Cheat) {
        if (committingCheatsChangesState.value) {
            // Already commiting changes. Cannot modify cheats now
            return
        }

        modifiedCheatSet.update {
            val cheatIndex = it.indexOfFirst { it.id == cheat.id }
            val updatedCheat = cheat.copy(enabled = !cheat.enabled)

            it.toMutableList().apply {
                if (cheatIndex >= 0) {
                    this[cheatIndex] = updatedCheat
                } else {
                    add(updatedCheat)
                }
            }.also {
                savedStateHandle[KEY_MODIFIED_CHEATS] = it.map { CheatParcelable.fromCheat(it) }
            }
        }
    }

    fun addNewCheat(cheatSubmissionForm: CheatSubmissionForm) {
        if (!cheatSubmissionForm.isValid()) return
        val selectedFolder = savedStateHandle.get<CheatFolderParcelable>(KEY_SELECTED_FOLDER) ?: return

        viewModelScope.launch {
            cheatsRepository.addCustomCheat(selectedFolder.toCheatFolder(), cheatSubmissionForm)
        }
    }

    fun updateCheat(originalCheat: Cheat, cheatSubmissionForm: CheatSubmissionForm) {
        if (!cheatSubmissionForm.isValid()) return
        if (originalCheat.name == cheatSubmissionForm.name && originalCheat.description == cheatSubmissionForm.description && originalCheat.code == cheatSubmissionForm.code) {
            // No changes were made. Do nothing
            return
        }

        val updatedCheat = originalCheat.copy(
            name = cheatSubmissionForm.name,
            description = cheatSubmissionForm.description.takeUnless { it.isBlank() },
            code = cheatSubmissionForm.code,
        )
        viewModelScope.launch {
            cheatsRepository.updateCheat(updatedCheat)
        }
    }

    /**
     * Recorded before the delete finishes, so an Undo tapped at once still finds it and waits for the delete. Returns false, and
     * there is no snackbar to show, while an earlier delete or restore of this cheat still runs.
     */
    fun deleteCheat(cheat: Cheat): Boolean {
        val selectedFolder = savedStateHandle.get<CheatFolderParcelable>(KEY_SELECTED_FOLDER) ?: return false
        val cheatId = cheat.id ?: return false
        if (cheatWrites[cheatId]?.isActive == true) {
            return false
        }

        val deleteJob = launchCheatWrite(cheatWrites, cheatId) {
            suspendRunCatching { cheatsRepository.deleteCheat(cheat) }.getOrElse {
                DebugLog.warn(DebugLog.TAG, "Could not delete the cheat", it)
                false
            }
        }
        deletedCheats.add(DeletedCheat(cheat, selectedFolder.toCheatFolder(), deleteJob))
        return true
    }

    fun undoCheatDeletion(cheat: Cheat) {
        val deletedCheat = deletedCheats.removeFirst { it.cheat.id == cheat.id } ?: return
        // Its folder was deleted after it, and the folder's Undo is still to come: the cheat can only go back with the folder
        val folderIndex = deletedFolders.indexOfFirst { it.folder.id == deletedCheat.folder.id }
        if (folderIndex >= 0) {
            val deletedFolder = deletedFolders[folderIndex]
            // The folder's copy has the cheat already when the cheat still showed at the folder delete
            if (deletedFolder.folder.cheats.none { it.id == deletedCheat.cheat.id }) {
                val folder = deletedFolder.folder.copy(cheats = deletedFolder.folder.cheats + deletedCheat.cheat)
                deletedFolders[folderIndex] = DeletedFolder(folder, deletedFolder.game, deletedFolder.deleteJob)
            }
            return
        }
        launchCheatWrite<Unit>(cheatWrites, deletedCheat.cheat.id) {
            // Only the delete that removed the cheat gives it back
            if (!deletedCheat.deleteJob.await()) {
                return@launchCheatWrite
            }
            // The cheat's folder can be deleted in between, by the folder delete or a DS cheat database import
            suspendRunCatching { cheatsRepository.addCheat(deletedCheat.folder, deletedCheat.cheat) }.onFailure {
                DebugLog.warn(DebugLog.TAG, "Could not restore the deleted cheat", it)
            }
        }
    }

    /** Drops the cheat's Undo when its snackbar ends, so the undo list holds only the snackbars that show or wait in the queue. */
    fun forgetCheatDeletion(cheat: Cheat) {
        deletedCheats.removeFirst { it.cheat.id == cheat.id }
    }

    /** Returns false while an earlier delete or restore of this folder still runs, as [deleteCheat] does. */
    fun deleteFolder(folder: CheatFolder): Boolean {
        val selectedGame = savedStateHandle.get<GameParcelable>(KEY_SELECTED_GAME)?.toGame() ?: return false
        val folderId = folder.id ?: return false
        if (folderWrites[folderId]?.isActive == true) {
            return false
        }

        // The stored copy takes this session's toggles, so an Undo writes the on or off state the screen showed
        val folderCheatIds = folder.cheats.map { it.id }.toSet()
        val folderToggles = modifiedCheatSet.value.filter { it.id in folderCheatIds }
        val storedFolder = folder.copy(cheats = folder.cheats.map { cheat -> folderToggles.firstOrNull { it.id == cheat.id } ?: cheat })

        // Recorded before the delete finishes, as in deleteCheat
        val deleteJob = launchCheatWrite(folderWrites, folderId) {
            val isDeleted = suspendRunCatching { cheatsRepository.deleteCheatFolder(folder) }.getOrElse {
                DebugLog.warn(DebugLog.TAG, "Could not delete the cheat folder", it)
                false
            }
            // The toggles go only with the folder: after a failed delete, the folder and its toggles stay
            if (isDeleted) {
                modifiedCheatSet.update { modifiedCheats ->
                    modifiedCheats.filter { it.id !in folderCheatIds }.also {
                        savedStateHandle[KEY_MODIFIED_CHEATS] = it.map { CheatParcelable.fromCheat(it) }
                    }
                }
            }
            isDeleted
        }
        deletedFolders.add(DeletedFolder(storedFolder, selectedGame, deleteJob))
        return true
    }

    fun undoFolderDeletion(folder: CheatFolder) {
        val deletedFolder = deletedFolders.removeFirst { it.folder.id == folder.id } ?: return
        launchCheatWrite<Unit>(folderWrites, deletedFolder.folder.id) {
            // Only the delete that removed the folder gives it back, as in undoCheatDeletion
            if (!deletedFolder.deleteJob.await()) {
                return@launchCheatWrite
            }
            // A DS cheat database import in between can delete the folder's game or database row
            suspendRunCatching { cheatsRepository.restoreCheatFolder(deletedFolder.folder, deletedFolder.game) }.onFailure {
                DebugLog.warn(DebugLog.TAG, "Could not restore the deleted cheat folder", it)
            }
        }
    }

    /** Drops the folder's Undo when its snackbar ends, as [forgetCheatDeletion] does. */
    fun forgetFolderDeletion(folder: CheatFolder) {
        deletedFolders.removeFirst { it.folder.id == folder.id }
    }

    private class DeletedFolder(val folder: CheatFolder, val game: Game, val deleteJob: Deferred<Boolean>)

    /** Runs a delete or restore of the cheat or folder [id], as the newest write of that ID in [writes]. */
    private fun <T> launchCheatWrite(writes: MutableMap<Long, Job>, id: Long?, block: suspend () -> T): Deferred<T> {
        val job = viewModelScope.async { block() }
        runningCheatWrites.add(job)
        if (id != null) {
            writes[id] = job
        }
        job.invokeOnCompletion {
            runningCheatWrites.remove(job)
            if (id != null) {
                writes.remove(id, job)
            }
        }
        return job
    }

    fun openEnabledCheats() {
        _openEnabledCheatsEvent.trySend(Unit)
    }

    fun commitCheatChanges() {
        if (committingCheatsChangesState.value) {
            // Already commiting changes. Do nothing
            return
        }

        _committingCheatsChangesState.value = true
        viewModelScope.launch {
            // An Undo tapped just before Back still writes the folder or cheat back. A write can start while this waits
            while (runningCheatWrites.isNotEmpty()) {
                runningCheatWrites.first().join()
            }
            if (modifiedCheatSet.value.isEmpty()) {
                _cheatChangesCommittedEvent.trySend(true)
            } else {
                suspendRunCatching {
                    cheatsRepository.updateCheatsStatus(modifiedCheatSet.value)
                }.fold(
                    onSuccess = { _cheatChangesCommittedEvent.trySend(true) },
                    onFailure = { _cheatChangesCommittedEvent.trySend(false) },
                )
            }
            _committingCheatsChangesState.value = false
        }
    }
}