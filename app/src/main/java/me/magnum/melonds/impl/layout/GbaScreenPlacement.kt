package me.magnum.melonds.impl.layout

import android.view.Display
import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.rom.RomSystem

/** Where a GBA game runs on a device with a second screen, and how the app keeps the other screen free; free of Android for unit tests. */
object GbaScreenPlacement {

    /** A task with an activity of ours visible on a display. */
    data class VisibleTask(val taskId: Int, val displayId: Int)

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

    /** The display the game must move to, or null when it needs no move ([chosenDisplayId] null: not GBA, or one screen). */
    fun moveTargetDisplayId(chosenDisplayId: Int?, currentDisplayId: Int): Int? {
        return chosenDisplayId?.takeIf { it != currentDisplayId }
    }

    /** Our tasks to move to the back while a GBA game keeps the other screen free: those visible on a display other than the game's. */
    fun tasksToPark(gameTaskId: Int, gameDisplayId: Int, visibleTasks: List<VisibleTask>): Set<Int> {
        return visibleTasks.filter { it.taskId != gameTaskId && it.displayId != gameDisplayId }.map { it.taskId }.toSet()
    }

    /** The parked tasks to bring back: only those still among [ownTaskIds], so a stale id never reorders another app's task. */
    fun tasksToReturn(parkedTaskIds: Set<Int>, ownTaskIds: Set<Int>): Set<Int> {
        return parkedTaskIds intersect ownTaskIds
    }
}
