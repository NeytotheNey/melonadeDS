package me.magnum.melonds.ui.emulator

import android.app.ActivityManager
import android.os.Handler
import android.view.WindowManager
import android.view.inspector.WindowInspector
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import androidx.lifecycle.Lifecycle
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.system.CompanionApps
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.ui.emulator.gbamascot.GbaMascotHost
import me.magnum.melonds.ui.emulator.launch.StopQuestion
import me.magnum.melonds.ui.emulator.model.EmulatorState
import me.magnum.melonds.ui.emulator.model.LaunchArgs

/** Reports the free screen of a GBA session, puts the mascot there and moves its game between the two built-in panels, with the focus repairs these need. */
internal class GbaScreenMover(
    private val activity: EmulatorActivity,
    private val handler: Handler,
    private val viewModel: EmulatorViewModel,
    private val settingsRepository: SettingsRepository,
    private val builtInPanels: BuiltInPanels,
    private val companionApps: CompanionApps,
    private val dualScreenLayoutController: DualScreenLayoutController,
    private val stopQuestion: StopQuestion,
    private val mascotHost: GbaMascotHost,
    private val isActivityStarted: () -> Boolean,
) {
    private companion object {
        // A move takes about 120 ms on the Retroid Pocket Duo
        const val MOVE_SETTLE_MS = 400L
        const val FOCUS_REPAIR_MS = 50L
        // A companion app that comes to the front later than this after a move keeps the focus, as it may be the player's touch
        const val COMPANION_START_MS = 1500L
        const val FOCUS_RETRY_MS = 200L
    }

    // The session and display last reported to DualScreenLayoutController, so our menus close when a GBA session starts or moves, not at a return to it
    private var reportedFreeScreen: String? = null
    // One frame later, after a display move the activity reports the new display, and a start's onNewIntent() has shown its stop question
    private val reportFreeScreen = Runnable {
        // The intent changes only with a confirmed switch, so it names the session from its first frame on
        val freeScreen = "${activity.keepsOtherScreenFree} ${ContextCompat.getDisplayOrDefault(activity).displayId} ${LaunchArgs.fromIntent(activity.intent)}"
        if (GbaScreenPlacement.reportsFreeScreen(freeScreen != reportedFreeScreen, isActivityStarted(), stopQuestion.pendingLaunchIntent != null)) {
            reportedFreeScreen = freeScreen
            dualScreenLayoutController.onFreeScreenChanged(activity)
        }
        moveNewGbaSessionToItsScreen()
        updateMascot()
    }
    // The target of the move that runs, or null; a further move waits until it is over
    private var moveDisplayId: Int? = null
    // True until the game took the focus back from the companion app or the mascot, or they had their time to start
    private var isCompanionStarted = false
    private val stopWaitingForCompanion = Runnable { isCompanionStarted = false }
    private val takeFocusFromCompanion = Runnable {
        val isResumed = activity.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)
        if (GbaScreenPlacement.takesFocusFromCompanion(isCompanionStarted, isTopResumed, isResumed, stopQuestion.pendingLaunchIntent != null)) {
            runCatching { activity.getSystemService<ActivityManager>()?.moveTaskToFront(activity.taskId, 0) }
                .onFailure { DebugLog.warn("EmulatorActivity", "Could not take the focus back from the companion app", it) }
            retryTakingFocus()
        }
    }
    private val finishMove = Runnable {
        val isOnTargetDisplay = ContextCompat.getDisplayOrDefault(activity).displayId == moveDisplayId
        moveDisplayId = null
        takeFocusFromCompanion.run()
        if (isOnTargetDisplay) {
            handler.removeCallbacks(repairLostFocus)
            repairLostFocus.run()
        }
        updateMascot()
    }
    private val repairLostFocus = Runnable {
        val hasFocusedWindow = WindowInspector.getGlobalWindowViews().any { it.hasWindowFocus() }
        if (GbaScreenPlacement.needsFocusRepair(isTopResumed, hasFocusedWindow, hasTwoPanels = builtInPanels.getBottomPanelId() != null)) {
            askForFocusAgain()
        }
    }
    // False while another app on the other screen has the player's input, also when this activity is resumed
    private var isTopResumed = false

    fun scheduleFreeScreenReport() {
        handler.removeCallbacks(reportFreeScreen)
        handler.post(reportFreeScreen)
    }

    /** Moves a GBA game that did not start on the screen the player chose there, one time per session. */
    private fun moveNewGbaSessionToItsScreen() {
        val session = getRunningGbaSession() ?: return
        val isResumed = activity.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)
        if (!GbaScreenPlacement.checksSessionScreen(session === viewModel.screenCheckedSession, isResumed, stopQuestion.pendingLaunchIntent != null)) {
            return
        }
        viewModel.screenCheckedSession = session
        val gameDisplayId = ContextCompat.getDisplayOrDefault(activity).displayId
        GbaScreenPlacement.newSessionMoveDisplayId(settingsRepository.getGbaGameScreen(), gameDisplayId, builtInPanels.getBottomPanelId())?.let { moveGame(it, isPlayerMove = false) }
    }

    private fun getRunningGbaSession(): EmulatorState.RunningRom? {
        return (viewModel.emulatorState.value as? EmulatorState.RunningRom)?.takeIf { it.rom.system == RomSystem.GBA }
    }

    /** Opens the mascot beside the game once it is on its screen, or closes him when he has no place there. */
    private fun updateMascot() {
        if (!activity.keepsOtherScreenFree) {
            mascotHost.close()
            return
        }
        // A finishing activity is still resumed when a report posted before runs
        val isResumed = activity.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED) && !activity.isFinishing
        if (!GbaScreenPlacement.placesMascot(moveDisplayId != null, isResumed, stopQuestion.pendingLaunchIntent != null)) {
            return
        }
        val session = getRunningGbaSession() ?: return
        if (mascotHost.update(session, ContextCompat.getDisplayOrDefault(activity).displayId)) {
            takeFocusFromMascot()
        }
    }

    /** Gives the keys back to the game after the mascot came up, was touched or closed. */
    fun takeFocusFromMascot() {
        waitForCompanion()
        // During a move, the end of the move asks
        if (moveDisplayId == null) {
            retryTakingFocus()
        }
    }

    private fun waitForCompanion() {
        isCompanionStarted = true
        handler.removeCallbacks(stopWaitingForCompanion)
        handler.postDelayed(stopWaitingForCompanion, COMPANION_START_MS)
    }

    /** Moves the running GBA game to the other built-in screen for this session, if there is one. */
    fun moveGbaGameForPlayer() {
        if (!viewModel.emulatorState.value.isRunning()) {
            return
        }
        GbaScreenPlacement.otherPanelId(ContextCompat.getDisplayOrDefault(activity).displayId, builtInPanels.getBottomPanelId())?.let { moveGame(it, isPlayerMove = true) }
    }

    /** Asks again until this activity is the top resumed one or the wait is over, since one request is not always enough (seen on the Duo). */
    private fun retryTakingFocus() {
        handler.removeCallbacks(takeFocusFromCompanion)
        handler.postDelayed(takeFocusFromCompanion, FOCUS_RETRY_MS)
    }

    private fun moveGame(displayId: Int, isPlayerMove: Boolean) {
        val leftDisplayId = ContextCompat.getDisplayOrDefault(activity).displayId
        if (moveDisplayId != null || !builtInPanels.isOn(displayId) || !dualScreenLayoutController.moveEmulator(activity, displayId)) {
            return
        }
        DebugLog.event { "The game moves to display $displayId" }
        moveDisplayId = displayId
        handler.removeCallbacks(takeFocusFromCompanion)
        isCompanionStarted = false
        if (startCompanion(isPlayerMove, displayId, leftDisplayId)) {
            waitForCompanion()
        }
        handler.postDelayed(finishMove, MOVE_SETTLE_MS)
    }

    /** Starts the companion app or the mascot on the screen the game leaves; false when there is none to start. */
    private fun startCompanion(isPlayerMove: Boolean, gameDisplayId: Int, leftDisplayId: Int): Boolean {
        // For a new session's move he waits until the game is on its screen
        val session = if (isPlayerMove) getRunningGbaSession() else null
        if (session != null && mascotHost.update(session, gameDisplayId)) {
            return true
        }
        val companionApp = GbaScreenPlacement.companionAppToStart(isPlayerMove, mascotHost.isChosen(), settingsRepository.getCompanionApp())
        return companionApp != null && companionApps.start(activity, companionApp, leftDisplayId)
    }

    /** Makes Android send the window its focus again: some moves to display 0 (seen on the Duo) leave the game without keys. */
    private fun askForFocusAgain() {
        DebugLog.event { "The game lost its keys in the move and asks for the focus again" }
        activity.window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
        // Never removed from the handler, so the flag always goes again
        handler.postDelayed({ activity.window.clearFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE) }, FOCUS_REPAIR_MS)
    }

    /** The activity's onTopResumedActivityChanged(), after its super call. */
    fun onTopResumedActivityChanged(isTopResumedActivity: Boolean) {
        isTopResumed = isTopResumedActivity
        if (isCompanionStarted && moveDisplayId == null) {
            if (isTopResumedActivity) {
                isCompanionStarted = false
                handler.removeCallbacks(takeFocusFromCompanion)
            } else {
                // A companion app slower than the move; not at once, as Home also starts with this call and pauses the game right after
                retryTakingFocus()
            }
        }
        // The player can touch the app on the other screen before the check after a move, so a return to the game checks too
        if (isTopResumedActivity && activity.keepsOtherScreenFree) {
            handler.removeCallbacks(repairLostFocus)
            handler.postDelayed(repairLostFocus, MOVE_SETTLE_MS)
        }
    }

    /** Drops the posted report, move end, focus repair and companion waits, for the activity's onDestroy(). */
    fun release() {
        handler.removeCallbacks(reportFreeScreen)
        handler.removeCallbacks(finishMove)
        handler.removeCallbacks(repairLostFocus)
        handler.removeCallbacks(takeFocusFromCompanion)
        handler.removeCallbacks(stopWaitingForCompanion)
    }
}
