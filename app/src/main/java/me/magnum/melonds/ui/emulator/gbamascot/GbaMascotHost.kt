package me.magnum.melonds.ui.emulator.gbamascot

import android.app.ActivityOptions
import android.content.Intent
import kotlinx.coroutines.flow.Flow
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DebugSwitches
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.GbaScreenPlacement.FreeScreenContent
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.companion.CompanionGames
import me.magnum.melonds.ui.emulator.mascot.RindMood
import me.magnum.melonds.ui.emulator.model.EmulatorState

/** The game session and display the mascot's activity was last opened for, and what it shows there: him or the game's panel. */
class GbaMascotPlace(val session: EmulatorState.RunningRom, val displayId: Int, val content: FreeScreenContent)

/** What the player closed in the game session, him, the game's panel or both. */
class GbaMascotClosing(val session: EmulatorState.RunningRom, val contents: Set<FreeScreenContent>)

/** Opens and closes the mascot, or the game's own panel in his place, on the built-in screen that the GBA game of [activity] leaves free. */
internal class GbaMascotHost(
    private val activity: EmulatorActivity,
    private val viewModel: EmulatorViewModel,
    private val settingsRepository: SettingsRepository,
    private val builtInPanels: BuiltInPanels,
    private val dualScreenLayoutController: DualScreenLayoutController,
    private val stage: GbaMascotStage,
    private val moods: Flow<RindMood>,
) {
    private var game: GbaMascotStage.Game? = null

    init {
        // A recreated activity finds him already there
        viewModel.mascotPlace?.takeIf { stage.game.value != null }?.let(::enterStage)
    }

    /** What belongs beside the game of [session], also when its player closed it. */
    fun chooseContent(session: EmulatorState.RunningRom): FreeScreenContent {
        return GbaScreenPlacement.freeScreenContent(
            hasGamePanel = CompanionGames.find(session.gbaCompanionId) != null,
            areGamePanelsOn = areGamePanelsOn(),
            isMascotChosen = readMode() != MODE_OFF,
            companionApp = settingsRepository.getCompanionApp(),
        )
    }

    /** Puts him or the game's panel beside the game of [session] on [gameDisplayId], or closes him when he has no place there; true when he was started. */
    fun update(session: EmulatorState.RunningRom, gameDisplayId: Int): Boolean {
        val content = chooseContent(session)
        val displayId = GbaScreenPlacement.mascotDisplayId(content, getClosedContents(session), gameDisplayId, builtInPanels.getBottomPanelId())
        if (displayId == null) {
            close()
            return false
        }
        val shown = viewModel.mascotPlace?.takeIf { it.session === session }
        val opens = GbaScreenPlacement.opensMascot(
            shownDisplayId = shown?.displayId,
            shownContent = shown?.content,
            displayId = displayId,
            content = content,
            isPanelOn = builtInPanels.isOn(displayId),
            hasOurScreen = dualScreenLayoutController.hasScreenBesideGame(displayId),
        )
        return opens && open(GbaMascotPlace(session, displayId, content))
    }

    private fun getClosedContents(session: EmulatorState.RunningRom) = viewModel.mascotClosing?.takeIf { it.session === session }?.contents.orEmpty()

    private fun open(place: GbaMascotPlace): Boolean {
        val displayId = place.displayId
        DebugLog.info(TAG, "opens on display $displayId, ${place.content}, mode ${readMode()}")
        // Also after a failed start, so the next display event doesn't try again
        viewModel.mascotPlace = place
        enterStage(place)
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
        viewModel.mascotPlace?.let { viewModel.mascotClosing = GbaMascotClosing(it.session, getClosedContents(it.session) + it.content) }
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

    private fun enterStage(place: GbaMascotPlace) {
        val companion = if (place.content == FreeScreenContent.GAME_PANEL) CompanionGames.find(place.session.gbaCompanionId) else null
        game = GbaMascotStage.Game(moods, isAnimated = readMode() != MODE_STILL, companion, ::onClosedByPlayer)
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

    // The settings alone in a release build, where the switches aren't read
    private fun areGamePanelsOn() = DebugSwitches.readInt("gbacompanion", if (settingsRepository.areGamePanelsEnabled()) 1 else 0) != 0

    private fun readMode() = DebugSwitches.readInt("gbamascot", if (settingsRepository.isMascotCompanion()) MODE_ANIMATED else MODE_OFF)

    private companion object {
        const val TAG = "GbaMascot"
        const val MODE_OFF = 0
        const val MODE_ANIMATED = 1
        const val MODE_STILL = 2
    }
}
