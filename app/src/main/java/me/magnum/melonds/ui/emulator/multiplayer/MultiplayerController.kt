package me.magnum.melonds.ui.emulator.multiplayer

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.multiplayer.MultiplayerStatus
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.MultiplayerManager

/** The most players in a game, the host included. */
const val MAX_MULTIPLAYER_PLAYERS = 16

private const val REFRESH_INTERVAL_MS = 500L
private const val MAX_SHOWN_GAMES = 8

/** The multiplayer session as the pause menu shows and changes it; it goes on while the menu is closed. Main thread only. */
class MultiplayerController(
    private val manager: MultiplayerManager,
    private val settingsRepository: SettingsRepository,
    private val sessionCoroutineScope: CoroutineScope,
) {
    private val _state = MutableStateFlow(MultiplayerState())
    val state = _state.asStateFlow()

    /** The address the player typed last. */
    val lastAddress: String get() = settingsRepository.getMultiplayerAddress()

    // Goes up with each host, join and leave, so an answer that comes late changes nothing
    private var attempt = 0
    private var isConnecting = false

    fun host() = connect(MultiplayerProblem.HOST_FAILED) { manager.host(getPlayerName(), MAX_MULTIPLAYER_PLAYERS) }

    fun join(address: String) = connect(MultiplayerProblem.JOIN_FAILED) { manager.join(getPlayerName(), address) }

    /** Joins the [address] the player typed and remembers it; false if it isn't an IP address. */
    fun joinTyped(address: String): Boolean {
        if (!isIpAddress(address)) {
            _state.update { it.copy(problem = MultiplayerProblem.BAD_ADDRESS) }
            return false
        }
        settingsRepository.setMultiplayerAddress(address)
        join(address)
        return true
    }

    /** Ends the session or gives up connecting. */
    fun leave() {
        attempt++
        isConnecting = false
        sessionCoroutineScope.launch {
            manager.leave()
            refresh()
        }
    }

    fun clearProblem() = _state.update { it.copy(problem = null) }

    /** Forgets the session of the last game, which ended with it. */
    fun reset() {
        attempt++
        isConnecting = false
        _state.value = MultiplayerState()
    }

    /** Keeps [state] up to date until cancelled. */
    suspend fun watch() {
        while (true) {
            refresh()
            delay(REFRESH_INTERVAL_MS)
        }
    }

    /** Looks for games until cancelled, after asking for the permission it needs. */
    suspend fun findGames() {
        if (!manager.requestNetworkAccess()) {
            _state.update { it.copy(problem = MultiplayerProblem.NO_PERMISSION) }
            return
        }
        try {
            // Without it the list stays empty, and a typed address still works
            manager.startDiscovery()
            awaitCancellation()
        } finally {
            withContext(NonCancellable) { manager.stopDiscovery() }
        }
    }

    private fun connect(failure: MultiplayerProblem, start: suspend () -> Boolean) {
        if (_state.value.isLinked) return
        val ownAttempt = ++attempt
        isConnecting = true
        _state.update { it.copy(status = MultiplayerStatus.CONNECTING, problem = null) }
        sessionCoroutineScope.launch {
            val isAllowed = manager.requestNetworkAccess()
            if (ownAttempt != attempt) return@launch
            val isStarted = isAllowed && start()
            if (ownAttempt != attempt) {
                // The leave came before the native side had started, so it ended nothing
                if (isStarted) {
                    manager.leave()
                    refresh()
                }
                return@launch
            }
            isConnecting = false
            if (!isStarted) {
                _state.update { it.copy(problem = if (isAllowed) failure else MultiplayerProblem.NO_PERMISSION) }
            }
            refresh()
        }
    }

    private suspend fun refresh() {
        val ownAttempt = attempt
        val status = manager.getStatus()
        val players = if (status == MultiplayerStatus.HOSTING || status == MultiplayerStatus.JOINED) manager.getPlayers() else emptyList()
        val games = if (status == MultiplayerStatus.DISCOVERING) manager.getGames().take(MAX_SHOWN_GAMES) else emptyList()
        val localAddress = if (status == MultiplayerStatus.HOSTING) manager.getLocalAddress() else null
        val isVpnOn = manager.isVpnOn()
        // A connect on its way has its own status, which the native session may not have yet
        if (isConnecting || ownAttempt != attempt) return
        _state.update {
            val problem = it.problem ?: MultiplayerProblem.LOST.takeIf { status == MultiplayerStatus.LOST }
            MultiplayerState(status, players, games, localAddress, problem, isVpnOn)
        }
    }

    private fun getPlayerName(): String = settingsRepository.getFirmwareConfiguration().nickname
}

/** Whether [text] is a whole IPv4 address. */
internal fun isIpAddress(text: String): Boolean {
    val parts = text.split('.')
    return parts.size == 4 && parts.all { part -> part.length in 1..3 && part.all { it in '0'..'9' } && part.toInt() <= 255 }
}
