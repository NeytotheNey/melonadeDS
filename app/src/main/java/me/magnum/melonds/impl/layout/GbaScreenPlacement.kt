package me.magnum.melonds.impl.layout

import android.view.Display
import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.rom.RomSystem

/** Where a GBA game runs on a device with a second screen, and how the app keeps the other screen free; free of Android for unit tests. */
object GbaScreenPlacement {

    /** A task with an activity of ours visible on a display; [canClose] false when its root is not ours or it holds a layout editor. */
    data class VisibleTask(val taskId: Int, val displayId: Int, val canClose: Boolean = true)

    /** The display a GBA game runs on, or null when the device has no second screen and the game starts as a DS game does. */
    fun gameDisplayId(choice: GbaGameScreen, secondScreenId: Int?): Int? {
        if (secondScreenId == null) {
            return null
        }
        return when (choice) {
            GbaGameScreen.MAIN -> Display.DEFAULT_DISPLAY
            GbaGameScreen.SECOND -> secondScreenId
        }
    }

    /** Whether the emulator shows its presentation on the other display; a GBA game leaves it free for another app. */
    fun showsPresentation(system: RomSystem?): Boolean {
        return system != RomSystem.GBA
    }

    /** Whether the other screen stays free; a session not known yet (a ROM by URI still loading) keeps [current], firmware has no [system]. */
    fun keepsOtherScreenFree(current: Boolean, isSessionKnown: Boolean, system: RomSystem?): Boolean {
        return if (isSessionKnown) !showsPresentation(system) else current
    }

    /** The launch display for a start from our UI, or null to start as before step 5: a live emulator's own, so it is not moved while it asks to stop, else a GBA game's chosen one. */
    fun launchDisplayId(gbaChosenDisplayId: Int?, liveEmulatorDisplayId: Int?): Int? {
        return liveEmulatorDisplayId ?: gbaChosenDisplayId
    }

    /** The display the running session belongs on: the chosen one for a GBA game, else null (it stays where it started, as before step 5). */
    fun sessionDisplayId(isGba: Boolean, gbaChosenDisplayId: Int?): Int? {
        return gbaChosenDisplayId?.takeIf { isGba }
    }

    /**
     * Whether the emulator restarts in a new activity instead of moving its task: Android (the Duo at least) finds no task on another
     * display for a start onto display 0, so a move there only makes a second instance.
     */
    fun movesByRestart(targetDisplayId: Int): Boolean {
        return targetDisplayId == Display.DEFAULT_DISPLAY
    }

    /** Whether a confirmed switch restarts the emulator: a GBA game off display 0 hands over to a session that may belong on display 0. */
    fun switchRestarts(keepsOtherScreenFree: Boolean, currentDisplayId: Int): Boolean {
        return keepsOtherScreenFree && currentDisplayId != Display.DEFAULT_DISPLAY
    }

    /** The display to move the session to now, or null: only while resumed, running and not asking to stop, to another display, asked once. */
    fun moveDisplayId(isResumed: Boolean, isRunning: Boolean, isStopQuestionPending: Boolean, targetDisplayId: Int?, currentDisplayId: Int, isAlreadyAsked: Boolean): Int? {
        if (!isResumed || !isRunning || isStopQuestionPending || isAlreadyAsked) {
            return null
        }
        return targetDisplayId?.takeIf { it != currentDisplayId }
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

    /** Whether the library opens again when the game exits: a GBA game started from it, with no activity of ours under the game and no library alive. */
    fun opensLibraryAtExit(keepsOtherScreenFree: Boolean, startedFromLibrary: Boolean, hasOursUnderGame: Boolean, isLibraryAlive: Boolean): Boolean {
        return keepsOtherScreenFree && startedFromLibrary && !hasOursUnderGame && !isLibraryAlive
    }

    /** The display beside a GBA game on [gameDisplayId], where a library the player opens goes; null when there is none. */
    fun otherDisplayId(gameDisplayId: Int, secondScreenId: Int?): Int? {
        return if (gameDisplayId == Display.DEFAULT_DISPLAY) secondScreenId else Display.DEFAULT_DISPLAY
    }
}
