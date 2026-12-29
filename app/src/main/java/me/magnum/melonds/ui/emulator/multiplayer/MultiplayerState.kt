package me.magnum.melonds.ui.emulator.multiplayer

import androidx.annotation.StringRes
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.multiplayer.MultiplayerGame
import me.magnum.melonds.domain.model.multiplayer.MultiplayerPlayer
import me.magnum.melonds.domain.model.multiplayer.MultiplayerStatus

/** Why there is no session, with what to try. */
enum class MultiplayerProblem(@StringRes val message: Int) {
    NO_PERMISSION(R.string.multiplayer_no_permission),
    HOST_FAILED(R.string.multiplayer_host_failed),
    JOIN_FAILED(R.string.multiplayer_join_failed),
    BAD_ADDRESS(R.string.multiplayer_bad_address),
    LOST(R.string.multiplayer_lost),
}

/** What the pause menu's Multiplayer page shows; [localAddress] is only looked up while hosting. */
data class MultiplayerState(
    val status: MultiplayerStatus = MultiplayerStatus.IDLE,
    val players: List<MultiplayerPlayer> = emptyList(),
    val games: List<MultiplayerGame> = emptyList(),
    val localAddress: String? = null,
    val problem: MultiplayerProblem? = null,
    val isVpnOn: Boolean = false,
) {
    /** Whether a session is on or on its way. */
    val isLinked: Boolean get() = status == MultiplayerStatus.CONNECTING || status == MultiplayerStatus.HOSTING || status == MultiplayerStatus.JOINED
}
