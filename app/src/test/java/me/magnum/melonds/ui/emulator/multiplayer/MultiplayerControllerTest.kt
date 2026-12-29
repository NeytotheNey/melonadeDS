package me.magnum.melonds.ui.emulator.multiplayer

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.FirmwareConfiguration
import me.magnum.melonds.domain.model.multiplayer.MultiplayerGame
import me.magnum.melonds.domain.model.multiplayer.MultiplayerPlayer
import me.magnum.melonds.domain.model.multiplayer.MultiplayerStatus
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.MultiplayerManager
import me.magnum.melonds.impl.retroachievements.fakeOf
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class MultiplayerControllerTest {

    private class FakeManager : MultiplayerManager {
        var status = MultiplayerStatus.IDLE
        var isAccessGiven = true
        var hasVpn = false
        val joinAnswer = CompletableDeferred<Boolean>()
        val calls = mutableListOf<String>()

        override suspend fun isPlayingWithOthers() = false
        override suspend fun requestNetworkAccess() = isAccessGiven
        override suspend fun getStatus() = status
        override suspend fun getPlayers() = listOf(MultiplayerPlayer("Ann", isHost = true, isLocal = true, isConnecting = false, pingMs = 0))
        override suspend fun getGames() = List(20) { MultiplayerGame("10.0.0.$it", "Game $it", 1, 2) }

        override suspend fun host(playerName: String, maxPlayers: Int): Boolean {
            calls += "host $playerName $maxPlayers"
            status = MultiplayerStatus.HOSTING
            return true
        }

        override suspend fun join(playerName: String, address: String): Boolean {
            calls += "join $playerName $address"
            return joinAnswer.await().also { status = if (it) MultiplayerStatus.JOINED else MultiplayerStatus.IDLE }
        }

        override suspend fun leave() {
            calls += "leave"
            status = MultiplayerStatus.IDLE
        }

        override suspend fun startDiscovery(): Boolean {
            calls += "start discovery"
            status = MultiplayerStatus.DISCOVERING
            return true
        }

        override suspend fun stopDiscovery() {
            calls += "stop discovery"
        }

        override suspend fun getLocalAddress() = "10.0.0.2"
        override suspend fun isVpnOn() = hasVpn
    }

    private var savedAddress = ""
    private val manager = FakeManager()
    private val settings = fakeOf<SettingsRepository>(
        mapOf(
            "getFirmwareConfiguration" to { FirmwareConfiguration("Ann", "", 1, 0, 1, 1, false, null) },
            "getMultiplayerAddress" to { savedAddress },
            "setMultiplayerAddress" to { args ->
                savedAddress = args[0] as String
                Unit
            },
        ),
    )
    private val scope = CoroutineScope(Job() + Dispatchers.Unconfined)
    private val controller = MultiplayerController(manager, settings, scope)
    private val state get() = controller.state.value

    @Test
    fun aHostShowsItsAddressAndPlayersUntilItLeaves() {
        controller.host()

        assertEquals(listOf("host Ann $MAX_MULTIPLAYER_PLAYERS"), manager.calls)
        assertEquals(MultiplayerStatus.HOSTING, state.status)
        assertEquals("10.0.0.2", state.localAddress)
        assertEquals(listOf("Ann"), state.players.map { it.name })

        controller.leave()

        assertEquals(MultiplayerState(), state)
    }

    @Test
    fun aFailedJoinSaysWhatToTry() {
        assertTrue(controller.joinTyped("10.0.0.9"))
        assertEquals(MultiplayerStatus.CONNECTING, state.status)

        manager.joinAnswer.complete(false)

        assertEquals("10.0.0.9", savedAddress)
        assertEquals(MultiplayerState(problem = MultiplayerProblem.JOIN_FAILED), state)
    }

    @Test
    fun aCanceledJoinIsNoFailure() {
        controller.join("10.0.0.9")
        controller.leave()
        manager.joinAnswer.complete(false)

        assertEquals(listOf("join Ann 10.0.0.9", "leave"), manager.calls)
        assertEquals(MultiplayerState(), state)
        assertEquals("", savedAddress)
    }

    @Test
    fun aCanceledJoinThatStillConnectsIsLeft() {
        controller.join("10.0.0.9")
        controller.leave()
        manager.joinAnswer.complete(true)

        assertEquals(listOf("join Ann 10.0.0.9", "leave", "leave"), manager.calls)
        assertEquals(MultiplayerState(), state)
    }

    @Test
    fun aBadAddressIsNotJoined() {
        assertFalse(controller.joinTyped("10.0.0"))

        assertEquals(MultiplayerProblem.BAD_ADDRESS, state.problem)
        assertEquals(emptyList<String>(), manager.calls)
    }

    @Test
    fun withoutThePermissionNothingStarts() {
        manager.isAccessGiven = false

        controller.host()
        assertEquals(MultiplayerState(problem = MultiplayerProblem.NO_PERMISSION), state)

        controller.clearProblem()
        scope.launch { controller.findGames() }
        assertEquals(MultiplayerProblem.NO_PERMISSION, state.problem)
        assertEquals(emptyList<String>(), manager.calls)
    }

    @Test
    fun theSearchRunsUntilItIsCanceledAndShowsAFewGames() {
        val search = scope.launch { controller.findGames() }
        val watch = scope.launch { controller.watch() }

        assertEquals(8, state.games.size)
        assertEquals(listOf("start discovery"), manager.calls)

        watch.cancel()
        search.cancel()
        assertEquals(listOf("start discovery", "stop discovery"), manager.calls)
    }

    @Test
    fun aVpnIsToldWhileItIsOn() {
        manager.hasVpn = true
        scope.launch { controller.watch() }.cancel()
        assertEquals(MultiplayerState(isVpnOn = true), state)

        controller.host()
        assertTrue(state.isVpnOn)

        manager.hasVpn = false
        scope.launch { controller.watch() }.cancel()
        assertFalse(state.isVpnOn)
    }

    @Test
    fun aLostSessionIsToldUntilTheNextOne() {
        manager.status = MultiplayerStatus.LOST
        val watch = scope.launch { controller.watch() }
        watch.cancel()

        assertEquals(MultiplayerProblem.LOST, state.problem)
        assertFalse(state.isLinked)

        controller.host()
        assertNull(state.problem)
    }

    @Test
    fun onlyAWholeIpv4AddressCounts() {
        listOf("10.0.0.1", "192.168.1.255", "0.0.0.0").forEach { assertTrue(it, isIpAddress(it)) }
        listOf("", "10.0.0", "10.0.0.", "10.0.0.256", "10.0.0.0001", "10.0.0.1.2", "10.0.0.a", "10..0.1").forEach { assertFalse(it, isIpAddress(it)) }
    }
}
