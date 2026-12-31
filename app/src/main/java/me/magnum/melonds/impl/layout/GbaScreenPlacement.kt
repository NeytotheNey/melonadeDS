package me.magnum.melonds.impl.layout

import android.view.Display
import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.rom.RomSystem

/** Where a GBA game runs on a device with a second screen, and how the app keeps the other screen free; free of Android for unit tests. */
object GbaScreenPlacement {

    /** A task with an activity of ours visible on a display; [canClose] false when its root is not ours or it holds a layout editor. */
    data class VisibleTask(val taskId: Int, val displayId: Int, val canClose: Boolean = true)

    /** What decides the display mode that the game's window asks for. */
    enum class WindowModeRule { NONE, LOCK_60HZ, GBA_PANELS }

    /** What belongs on the screen that a GBA game leaves free; all but the app show in the mascot's activity. */
    enum class FreeScreenContent { NOTHING, GAME_PANEL, MASCOT, APP }

    /** The display of the player's [choice] for GBA games, or null when the device does not have two built-in panels. */
    fun chosenDisplayId(choice: GbaGameScreen, bottomPanelId: Int?): Int? {
        return when (choice) {
            GbaGameScreen.TOP -> Display.DEFAULT_DISPLAY
            GbaGameScreen.BOTTOM -> bottomPanelId
        }.takeIf { bottomPanelId != null }
    }

    /** The panel a GBA game from our UI starts on: the chosen one, or the other one while that is off; null without two built-in panels. */
    fun startDisplayId(choice: GbaGameScreen, bottomPanelId: Int?, isPanelOn: (Int) -> Boolean): Int? {
        val chosenDisplayId = chosenDisplayId(choice, bottomPanelId) ?: return null
        return if (isPanelOn(chosenDisplayId)) chosenDisplayId else otherPanelId(chosenDisplayId, bottomPanelId)
    }

    /** The built-in panel beside the one a game is on, or null when the game is not on one of two built-in panels. */
    fun otherPanelId(gameDisplayId: Int, bottomPanelId: Int?): Int? {
        return when {
            bottomPanelId == null -> null
            gameDisplayId == Display.DEFAULT_DISPLAY -> bottomPanelId
            gameDisplayId == bottomPanelId -> Display.DEFAULT_DISPLAY
            else -> null
        }
    }

    /** The rule for the game's window: a GBA game on one of two built-in panels has its own, whatever the 60 Hz lock says, and fast-forward has none. */
    fun windowModeRule(isGbaSession: Boolean, gameDisplayId: Int, bottomPanelId: Int?, isLock60HzEnabled: Boolean, isFastForwarding: Boolean): WindowModeRule {
        return when {
            isFastForwarding -> WindowModeRule.NONE
            isGbaSession && otherPanelId(gameDisplayId, bottomPanelId) != null -> WindowModeRule.GBA_PANELS
            isLock60HzEnabled -> WindowModeRule.LOCK_60HZ
            else -> WindowModeRule.NONE
        }
    }

    /** The panel a new GBA session moves to, or null when it already runs on the chosen one or not on one of two built-in panels. */
    fun newSessionMoveDisplayId(choice: GbaGameScreen, gameDisplayId: Int, bottomPanelId: Int?): Int? {
        return otherPanelId(gameDisplayId, bottomPanelId)?.takeIf { it == chosenDisplayId(choice, bottomPanelId) }
    }

    /** Whether to check a GBA session's screen now: one time per session, so the player's own move stays, and never from the background or while asking to stop. */
    fun checksSessionScreen(isSessionChecked: Boolean, isResumed: Boolean, isStopQuestionPending: Boolean): Boolean {
        return !isSessionChecked && isResumed && !isStopQuestionPending
    }

    /** What the settings put beside a GBA game: its own panel, if it has one and those are on, goes before the mascot and the app. */
    fun freeScreenContent(hasGamePanel: Boolean, areGamePanelsOn: Boolean, isMascotChosen: Boolean, companionApp: String?): FreeScreenContent {
        return when {
            hasGamePanel && areGamePanelsOn -> FreeScreenContent.GAME_PANEL
            isMascotChosen -> FreeScreenContent.MASCOT
            companionApp != null -> FreeScreenContent.APP
            else -> FreeScreenContent.NOTHING
        }
    }

    /** The app that starts on the screen a GBA game leaves, or null: only for the player's own move, not for a new session's move to its screen, and not in place of other [content]. */
    fun companionAppToStart(isPlayerMove: Boolean, content: FreeScreenContent, companionApp: String?): String? {
        return companionApp.takeIf { isPlayerMove && content == FreeScreenContent.APP }
    }

    /** Whether to look for the mascot's place now: while the game is in use, stays on its screen and does not ask to stop. */
    fun placesMascot(isMoving: Boolean, isResumed: Boolean, isStopQuestionPending: Boolean): Boolean {
        return !isMoving && isResumed && !isStopQuestionPending
    }

    /** The built-in panel beside a GBA game where the mascot's activity belongs with this [content], or null when it has none or the player closed that in this session; an external monitor never is one. */
    fun mascotDisplayId(content: FreeScreenContent, closedContents: Set<FreeScreenContent>, gameDisplayId: Int, bottomPanelId: Int?): Int? {
        val isInActivity = content == FreeScreenContent.GAME_PANEL || content == FreeScreenContent.MASCOT
        return otherPanelId(gameDisplayId, bottomPanelId).takeIf { isInActivity && content !in closedContents }
    }

    /** Whether the mascot's activity starts on [displayId] with this [content]: not again for what this session opened last, since another app may cover it, and never over a screen of ours. */
    fun opensMascot(shownDisplayId: Int?, shownContent: FreeScreenContent?, displayId: Int, content: FreeScreenContent, isPanelOn: Boolean, hasOurScreen: Boolean): Boolean {
        return isPanelOn && !hasOurScreen && (shownDisplayId != displayId || shownContent != content)
    }

    /** Whether the game takes the keys back from the mascot: he is the app in use, or he just closed and what was under him is; any other app in front is the player's choice. */
    fun takesFocusFromMascot(isMascotInFront: Boolean, hasMascotJustClosed: Boolean, isGameInFront: Boolean, isGameTaskResumed: Boolean, isMoving: Boolean): Boolean {
        return isGameTaskResumed && !isMoving && (isMascotInFront || (hasMascotJustClosed && !isGameInFront))
    }

    /** Whether activities stop for the player's own doing; sleep stops them after the device is no longer interactive, and a lock screen keeps them stopped after the wake. */
    fun isDeviceInUse(isInteractive: Boolean, isLocked: Boolean): Boolean {
        return isInteractive && !isLocked
    }

    /** Whether the mascot's activity, as it stops, was covered by another app or the launcher; sleep and the lock screen stop it too. */
    fun isMascotCovered(isDeviceInUse: Boolean, isPanelOn: Boolean): Boolean {
        return isDeviceInUse && isPanelOn
    }

    /** Whether the player left a GBA game, some time after an activity in its task paused: for the launcher or another app, not for our own screens, a file picker, sleep or the lock screen. */
    fun isGameLeft(isTaskResumed: Boolean, wasDeviceInUse: Boolean, isPanelOn: Boolean, isOtherAppOpened: Boolean): Boolean {
        return !isTaskResumed && wasDeviceInUse && isPanelOn && !isOtherAppOpened
    }

    /** Whether the game takes the focus back now from the app that started beside it; not when the player left the game or answers a stop question. */
    fun takesFocusFromCompanion(isCompanionStarted: Boolean, isTopResumed: Boolean, isResumed: Boolean, isStopQuestionPending: Boolean): Boolean {
        return isCompanionStarted && !isTopResumed && isResumed && !isStopQuestionPending
    }

    /** Whether a start that replaces a GBA game needs a task of its own on display 0, since a DS game or the firmware uses both panels. */
    fun replacementLeavesBottomPanel(replacesGbaGame: Boolean, isGbaStart: Boolean, gameDisplayId: Int, bottomPanelId: Int?): Boolean {
        return replacesGbaGame && !isGbaStart && bottomPanelId != null && gameDisplayId == bottomPanelId
    }

    /** Whether a game lost its keys in a move: Android counts it as the app in use, but none of our windows has the focus. */
    fun needsFocusRepair(isTopResumed: Boolean, hasFocusedWindow: Boolean, hasTwoPanels: Boolean): Boolean {
        return isTopResumed && !hasFocusedWindow && hasTwoPanels
    }

    /** Whether the emulator shows its presentation on the other display; a GBA game leaves it free for another app. */
    fun showsPresentation(system: RomSystem?): Boolean {
        return system != RomSystem.GBA
    }

    /** Whether the other screen stays free; a session not known yet (a ROM by URI still loading) keeps [current], firmware has no [system]. */
    fun keepsOtherScreenFree(current: Boolean, isSessionKnown: Boolean, system: RomSystem?): Boolean {
        return if (isSessionKnown) !showsPresentation(system) else current
    }

    /** The launch display for a start from our UI, or null to start as before step 5: a live emulator's own, so it is not moved while it asks to stop, else a GBA game's. */
    fun launchDisplayId(gbaDisplayId: Int?, liveEmulatorDisplayId: Int?): Int? {
        return liveEmulatorDisplayId ?: gbaDisplayId
    }

    /** Whether to report a free-screen state to DualScreenLayoutController now: a change, while started and not asking to stop (the answer may end the GBA game). */
    fun reportsFreeScreen(isChanged: Boolean, isStarted: Boolean, isStopQuestionPending: Boolean): Boolean {
        return isChanged && isStarted && !isStopQuestionPending
    }

    /** Our menu tasks to close while a GBA game keeps the other screen free: those visible on a display other than the game's. */
    fun tasksToClose(gameTaskId: Int, gameDisplayId: Int, visibleTasks: List<VisibleTask>): Set<Int> {
        val closable = visibleTasks.filter { it.taskId != gameTaskId && it.displayId != gameDisplayId }.groupBy { it.taskId }
        return closable.filterValues { tasks -> tasks.all { it.canClose } }.keys
    }

    /** Whether the library opens again when the game exits: a GBA game started from it, with no activity of ours under the game and no library visible or on the game's display. */
    fun opensLibraryAtExit(keepsOtherScreenFree: Boolean, startedFromLibrary: Boolean, hasOursUnderGame: Boolean, isLibraryInReach: Boolean): Boolean {
        return keepsOtherScreenFree && startedFromLibrary && !hasOursUnderGame && !isLibraryInReach
    }

    /** The display beside a GBA game on [gameDisplayId], where a library the player opens goes; null when there is none. */
    fun otherDisplayId(gameDisplayId: Int, secondScreenId: Int?): Int? {
        return if (gameDisplayId == Display.DEFAULT_DISPLAY) secondScreenId else Display.DEFAULT_DISPLAY
    }
}
