package me.magnum.melonds.ui.romlist

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.mapLatest
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.RomMetadataRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.retroachievements.RAGameListCache
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncScheduler
import me.magnum.melonds.impl.retroachievements.gamesOfSystem
import me.magnum.melonds.impl.retroachievements.searchGameList
import me.magnum.rcheevosapi.RAWebApiKeyStore
import me.magnum.rcheevosapi.exception.RAWebApiException
import me.magnum.rcheevosapi.model.RAGameListEntry
import javax.inject.Inject

/** Picking a RetroAchievements game by hand for a ROM, searched in the cached game list, and undoing it. */
@HiltViewModel
class RomMatchViewModel @Inject constructor(
    private val gameListCache: RAGameListCache,
    private val romMetadataRepository: RomMetadataRepository,
    private val syncScheduler: RomMetadataSyncScheduler,
    private val keyStore: RAWebApiKeyStore,
    private val settingsRepository: SettingsRepository,
) : ViewModel() {

    private companion object {
        const val MAX_RESULTS = 100
    }

    /** The ROM being matched; [isChange] when it already shows a game. */
    data class Target(val romHash: String, val system: RomSystem, val isChange: Boolean)

    sealed interface GameListState {
        data object Loading : GameListState
        data object NoKey : GameListState
        data object KeyRejected : GameListState
        data object Failed : GameListState
        data class Loaded(val games: List<RAGameListEntry>) : GameListState
    }

    private val _target = MutableStateFlow<Target?>(null)
    val target = _target.asStateFlow()

    private val _query = MutableStateFlow("")
    val query = _query.asStateFlow()

    private val _gameList = MutableStateFlow<GameListState>(GameListState.Loading)
    val gameList = _gameList.asStateFlow()
    private var loadJob: Job? = null

    /** The last search done; read it through [currentResults], since it can lag behind the query or be from an earlier opening. */
    @OptIn(ExperimentalCoroutinesApi::class)
    val search: StateFlow<GameSearch?> = combine(_gameList, _query, _target.map { it?.system }.distinctUntilChanged()) { state, query, system -> Triple(state, query, system) }
        .mapLatest { (state, query, system) ->
            if (state is GameListState.Loaded && system != null) {
                GameSearch(state.games, system, query, searchGameList(gamesOfSystem(state.games, system), query, MAX_RESULTS))
            } else {
                null
            }
        }
        .flowOn(Dispatchers.Default)
        .stateIn(viewModelScope, SharingStarted.WhileSubscribed(), null)

    init {
        viewModelScope.launch {
            // The list and its pictures are downloads for the game's details too
            settingsRepository.observeCoverDownloadAnswer().filter { it != true }.collect {
                loadJob?.cancel()
                close()
            }
        }
    }

    /** Does nothing unless the player said yes to downloading covers. */
    fun open(romHash: String, system: RomSystem, initialQuery: String, isChange: Boolean) {
        if (settingsRepository.getCoverDownloadAnswer() != true) {
            return
        }
        _target.value = Target(romHash, system, isChange)
        _query.value = initialQuery
        loadGameList()
    }

    fun close() {
        _target.value = null
    }

    fun setQuery(query: String) {
        _query.value = query
    }

    fun pick(game: RAGameListEntry) {
        val target = _target.value ?: return
        close()
        // Once the match is written, its art cleanup and the new sync must happen even if the screen goes away
        viewModelScope.launch {
            withContext(NonCancellable) {
                romMetadataRepository.setManualMatch(target.romHash, game)
                syncScheduler.onManualMatchChanged()
            }
        }
    }

    fun removeMatch(romHash: String) {
        viewModelScope.launch {
            withContext(NonCancellable) {
                romMetadataRepository.removeManualMatch(romHash)
                syncScheduler.onManualMatchChanged()
            }
        }
    }

    private fun loadGameList() {
        if (keyStore.getApiKey() == null) {
            loadJob?.cancel()
            _gameList.value = GameListState.NoKey
            return
        }
        // Loaded once per screen; the cache decides whether that needs a download
        if (_gameList.value is GameListState.Loaded || loadJob?.isActive == true) {
            return
        }

        _gameList.value = GameListState.Loading
        loadJob = viewModelScope.launch {
            _gameList.value = gameListCache.getGames().fold(
                onSuccess = { GameListState.Loaded(it) },
                onFailure = {
                    when (it) {
                        is RAWebApiException.MissingKey -> GameListState.NoKey
                        is RAWebApiException.InvalidKey -> GameListState.KeyRejected
                        else -> GameListState.Failed
                    }
                },
            )
        }
    }
}

/** Results of searching the games of [system] in [games] for [query]. */
data class GameSearch(val games: List<RAGameListEntry>, val system: RomSystem, val query: String, val results: List<RAGameListEntry>)

/** The results for [query] among [system]'s games in [gameList], or null while they are still being searched. */
fun currentResults(gameList: RomMatchViewModel.GameListState, system: RomSystem, query: String, search: GameSearch?): List<RAGameListEntry>? {
    if (gameList !is RomMatchViewModel.GameListState.Loaded || search == null) {
        return null
    }
    // Equality, as the state flow uses: a reload into an equal list keeps the search, and the same list compares at once
    return search.results.takeIf { search.games == gameList.games && search.system == system && search.query == query }
}
