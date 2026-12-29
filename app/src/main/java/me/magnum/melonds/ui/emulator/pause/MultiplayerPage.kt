package me.magnum.melonds.ui.emulator.pause

import android.annotation.SuppressLint
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.multiplayer.MultiplayerGame
import me.magnum.melonds.domain.model.multiplayer.MultiplayerPlayer
import me.magnum.melonds.domain.model.multiplayer.MultiplayerStatus
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalSegment
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.emulator.multiplayer.MultiplayerController
import me.magnum.melonds.ui.emulator.multiplayer.MultiplayerState

private const val MAX_ADDRESS_LENGTH = 15
private const val ERASE_KEY = "\u232B"

// Drawn keys, as the menu can be on a second screen, where no keyboard opens, and a controller has none
private val ADDRESS_KEYS = listOf(listOf("1", "2", "3", "4", "5", "6"), listOf("7", "8", "9", "0", ".", ERASE_KEY))
private val KEY_GAP = 6.dp

/** The Multiplayer page: the session when one is on or on its way, else the open [step] to start one. */
// Lint follows the menu's lambda from onStart(), but the effects start once per composition
@SuppressLint("RepeatOnLifecycleWrongUsage")
@Composable
internal fun MultiplayerPage(menu: PauseMenuState, step: MultiplayerStep, controller: MultiplayerController, rowHeight: Dp, modifier: Modifier) {
    val state by controller.state.collectAsState()
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    LaunchedEffect(controller, lifecycle) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { controller.watch() }
    }
    val isFinding = step != MultiplayerStep.START && !state.isLinked
    LaunchedEffect(controller, lifecycle, isFinding) {
        if (isFinding) lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { controller.findGames() }
    }
    // A session starts over at the first step when it ends
    LaunchedEffect(menu, state.isLinked) {
        if (state.isLinked) menu.openMultiplayer(MultiplayerStep.START)
    }
    // The item with the focus can be gone
    LaunchedEffect(menu, step, state.status, state.games) { menu.ensureFocus() }

    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(TAB_GAP)) {
        state.problem?.let { Note(stringResource(it.message), TerminalTheme.colors.danger) }
        if (state.isVpnOn) Note(stringResource(R.string.multiplayer_vpn_on), TerminalTheme.colors.ink)
        when {
            state.status == MultiplayerStatus.CONNECTING -> {
                Note(stringResource(R.string.multiplayer_connecting))
                EndButton(R.string.cancel, controller)
            }
            state.isLinked -> Session(state, controller)
            step == MultiplayerStep.START -> StartRows(menu, controller, rowHeight)
            step == MultiplayerStep.JOIN -> JoinRows(menu, state.games, controller, rowHeight)
            else -> AddressEntry(controller)
        }
    }
}

@Composable
private fun Note(text: String, color: Color = TerminalTheme.colors.dim) = TerminalText(text, style = TerminalTheme.typography.mono13, color = color)

@Composable
private fun EndButton(text: Int, controller: MultiplayerController) {
    val item = rememberMenuItem("pause_multiplayer_end", controller::leave)
    TerminalBoxButton(stringResource(text), item.onClick, item.modifier.fillMaxWidth(), focused = item.focused, danger = true)
}

@Composable
private fun StartRows(menu: PauseMenuState, controller: MultiplayerController, rowHeight: Dp) {
    Note(stringResource(R.string.multiplayer_about))
    Column {
        MenuRow("pause_multiplayer_host", R.string.multiplayer_host, R.string.multiplayer_host_summary, rowHeight, onClick = controller::host)
        MenuRow("pause_multiplayer_join", R.string.multiplayer_join, R.string.multiplayer_join_summary, rowHeight) {
            controller.clearProblem()
            menu.openMultiplayer(MultiplayerStep.JOIN)
        }
    }
}

@Composable
private fun JoinRows(menu: PauseMenuState, games: List<MultiplayerGame>, controller: MultiplayerController, rowHeight: Dp) {
    if (games.isEmpty()) Note(stringResource(R.string.multiplayer_searching))
    Column {
        MenuRow("pause_multiplayer_address", R.string.multiplayer_enter_address, R.string.multiplayer_enter_address_summary, rowHeight) {
            controller.clearProblem()
            menu.openMultiplayer(MultiplayerStep.ADDRESS)
        }
        games.forEach { game ->
            val item = rememberMenuItem("pause_multiplayer_game_${game.address}", { controller.join(game.address) })
            val summary = stringResource(R.string.multiplayer_game_summary, game.playerCount, game.maxPlayers, game.address)
            PauseMenuRow(game.name, summary, on = null, item.onClick, item.focused, rowHeight, item.modifier)
        }
    }
}

@Composable
private fun AddressEntry(controller: MultiplayerController) {
    var address by rememberSaveable { mutableStateOf(controller.lastAddress) }
    val colors = TerminalTheme.colors
    val label = stringResource(R.string.multiplayer_ip_address)
    TerminalText(
        text = address.ifEmpty { label },
        modifier = Modifier.fillMaxWidth().terminalBox(Color.Transparent, colors.line).padding(horizontal = 14.dp, vertical = 10.dp).semantics { contentDescription = "$label $address" },
        style = TerminalTheme.typography.mono16,
        color = if (address.isEmpty()) colors.dim else colors.ink,
        maxLines = 1,
    )
    Column(verticalArrangement = Arrangement.spacedBy(KEY_GAP)) {
        ADDRESS_KEYS.forEach { row ->
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(KEY_GAP)) {
                row.forEach { key ->
                    AddressKey(key, Modifier.weight(1f)) {
                        controller.clearProblem()
                        address = if (key == ERASE_KEY) address.dropLast(1) else (address + key).take(MAX_ADDRESS_LENGTH)
                    }
                }
            }
        }
    }
    val join = rememberMenuItem("pause_multiplayer_join_address", { controller.joinTyped(address) })
    TerminalBoxButton(stringResource(R.string.multiplayer_join_address), join.onClick, join.modifier.fillMaxWidth(), focused = join.focused)
}

@Composable
private fun AddressKey(key: String, modifier: Modifier, onClick: () -> Unit) {
    val item = rememberMenuItem("pause_multiplayer_key_$key", onClick)
    val erase = stringResource(R.string.multiplayer_erase)
    val spoken = if (key == ERASE_KEY) Modifier.semantics { contentDescription = erase } else Modifier
    TerminalSegment(key, selected = false, item.onClick, item.modifier.then(modifier).then(spoken), focused = item.focused, role = Role.Button)
}

@Composable
private fun Session(state: MultiplayerState, controller: MultiplayerController) {
    if (state.status == MultiplayerStatus.HOSTING) {
        val address = state.localAddress
        TerminalText(
            if (address != null) stringResource(R.string.multiplayer_your_address, address) else stringResource(R.string.multiplayer_no_address),
            style = TerminalTheme.typography.mono16,
            color = TerminalTheme.colors.ink,
        )
        Note(stringResource(R.string.multiplayer_hosting_hint))
    } else {
        Note(stringResource(R.string.multiplayer_joined_hint))
    }
    Column { state.players.forEach { PlayerLine(it) } }
    EndButton(R.string.multiplayer_leave, controller)
}

@Composable
private fun PlayerLine(player: MultiplayerPlayer) {
    val colors = TerminalTheme.colors
    val style = TerminalTheme.typography.mono14
    Row(
        Modifier.fillMaxWidth().terminalDashedDivider(colors.line).heightIn(min = 40.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TerminalText(player.name, Modifier.weight(1f), style, colors.ink, maxLines = 1)
        if (player.isHost) TerminalText(stringResource(R.string.multiplayer_player_host), style = style, color = colors.dim, maxLines = 1)
        val detail = when {
            player.isLocal -> stringResource(R.string.multiplayer_player_you)
            player.isConnecting -> stringResource(R.string.multiplayer_connecting)
            else -> stringResource(R.string.multiplayer_ping, player.pingMs)
        }
        TerminalText(detail, style = style, color = colors.dim, maxLines = 1)
    }
}
