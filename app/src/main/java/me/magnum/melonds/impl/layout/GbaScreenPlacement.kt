package me.magnum.melonds.impl.layout

import android.view.Display
import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.rom.RomSystem

/** Where a GBA game runs on a device with a second screen, and how the app keeps the other screen free; free of Android for unit tests. */
object GbaScreenPlacement {

    /** A task with an activity of ours visible on a display; [canClose] false when its root is not ours or it holds a layout editor. */
    data class VisibleTask(val taskId: Int, val displayId: Int, val canClose: Boolean = true)

    /** The display of the player's [choice] for GBA games, or null when the device does not have two built-in panels. */
    fun chosenDisplayId(choice: GbaGameScreen, bottomPanelId: Int?): Int? {
        return when (choice) {
            GbaGameScreen.TOP -> Display.DEFAULT_DISPLAY
            GbaGameScreen.BOTTOM -> bottomPanelId
        }.takeIf { bottomPanelId != null }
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

    /** Whether the library opens again when the game exits: a GBA game started from it, with no activity of ours under the game and no library alive. */
    fun opensLibraryAtExit(keepsOtherScreenFree: Boolean, startedFromLibrary: Boolean, hasOursUnderGame: Boolean, isLibraryAlive: Boolean): Boolean {
        return keepsOtherScreenFree && startedFromLibrary && !hasOursUnderGame && !isLibraryAlive
    }

    /** The display beside a GBA game on [gameDisplayId], where a library the player opens goes; null when there is none. */
    fun otherDisplayId(gameDisplayId: Int, secondScreenId: Int?): Int? {
        return if (gameDisplayId == Display.DEFAULT_DISPLAY) secondScreenId else Display.DEFAULT_DISPLAY
    }
}
