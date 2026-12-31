package me.magnum.melonds.ui.emulator.gbamascot

import android.app.ActivityOptions
import android.content.Intent
import kotlinx.coroutines.flow.Flow
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DebugSwitches
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.companion.CompanionGames
import me.magnum.melonds.ui.emulator.mascot.RindMood
import me.magnum.melonds.ui.emulator.model.EmulatorState

/** The game session and display the mascot was last opened for. */
class GbaMascotPlace(val session: EmulatorState.RunningRom, val displayId: Int)

/** Opens and closes the mascot on the built-in screen that the GBA game of [activity] leaves free. */
internal class GbaMascotHost(
    private val activity: EmulatorActivity,
    private val viewModel: EmulatorViewModel,
    private val settingsRepository: SettingsRepository,
    private val builtInPanels: BuiltInPanels,
    private val stage: GbaMascotStage,
    private val moods: Flow<RindMood>,
) {
    private var game: GbaMascotStage.Game? = null

    init {
        // A recreated activity finds him already there
        if (viewModel.mascotPlace != null && stage.game.value != null) {
            enterStage()
        }
    }

    /** Whether he takes the companion's place, also in a session whose player closed him. */
    fun isChosen() = readMode() != MODE_OFF

    /** Puts him beside the game of [session] on [gameDisplayId], or closes him when he has no place there; true when he was started. */
    fun update(session: EmulatorState.RunningRom, gameDisplayId: Int): Boolean {
        val isClosedByPlayer = session === viewModel.mascotClosedSession
        val displayId = GbaScreenPlacement.mascotDisplayId(isChosen(), isClosedByPlayer, gameDisplayId, builtInPanels.getBottomPanelId())
        if (displayId == null) {
            close()
            return false
        }
        val shownDisplayId = viewModel.mascotPlace?.takeIf { it.session === session }?.displayId
        return GbaScreenPlacement.opensMascot(shownDisplayId, displayId, builtInPanels.isOn(displayId)) && open(session, displayId)
    }

    private fun open(session: EmulatorState.RunningRom, displayId: Int): Boolean {
        DebugLog.info(TAG, "opens on display $displayId, mode ${readMode()}")
        // Also after a failed start, so the next display event doesn't try again
        viewModel.mascotPlace = GbaMascotPlace(session, displayId)
        enterStage()
        // The flag, as Android ignores an animation from ActivityOptions when a whole task opens
        val intent = Intent(activity, GbaMascotActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_NO_ANIMATION)
        return runCatching { activity.startActivity(intent, ActivityOptions.makeBasic().setLaunchDisplayId(displayId).toBundle()) }
            .onFailure {
                DebugLog.warn(TAG, "Could not start on display $displayId", it)
                leaveStage()
            }.isSuccess
    }

    /** Closes him until the next [update]. */
    fun close() {
        if (viewModel.mascotPlace == null) {
            return
        }
        DebugLog.info(TAG, "closes")
        viewModel.mascotPlace = null
        leaveStage()
    }

    private fun onClosedByPlayer() {
        viewModel.mascotClosedSession = viewModel.mascotPlace?.session
        close()
    }

    /** Whether another app or the launcher is over him on a panel that is on; one that sleeps alone may have stopped him before it read as off. */
    fun isCovered(): Boolean {
        val displayId = viewModel.mascotPlace?.displayId ?: return false
        return stage.isCovered && builtInPanels.isOn(displayId)
    }

    /** Closes him as the player left the game; one who [wasCovered] keeps his place, so the return does not open him over that app. */
    fun onGameLeft(wasCovered: Boolean) {
        if (game == null) {
            return
        }
        if (wasCovered && isCovered()) {
            DebugLog.info(TAG, "closes under another app")
            leaveStage()
        } else {
            close()
        }
    }

    private fun enterStage() {
        game = GbaMascotStage.Game(moods, isAnimated = readMode() != MODE_STILL, companion = findCompanion(), ::onClosedByPlayer)
        stage.game.value = game
    }

    private fun leaveStage() {
        // The next game may be on already
        if (game != null && stage.game.value === game) {
            stage.onClosing()
            stage.game.value = null
            stage.checkFocus?.invoke()
        }
        game = null
    }

    private fun findCompanion() = if (DebugSwitches.readInt("gbacompanion", 1) != 0) CompanionGames.find(MelonEmulator.getGbaCompanionId()) else null

    // The setting alone in a release build, where the switch isn't read
    private fun readMode() = DebugSwitches.readInt("gbamascot", if (settingsRepository.isMascotCompanion()) MODE_ANIMATED else MODE_OFF)

    private companion object {
        const val TAG = "GbaMascot"
        const val MODE_OFF = 0
        const val MODE_ANIMATED = 1
        const val MODE_STILL = 2
    }
}
