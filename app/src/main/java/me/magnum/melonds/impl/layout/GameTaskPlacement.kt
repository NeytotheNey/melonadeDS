package me.magnum.melonds.impl.layout

/** Which task a game runs in on a device with a second screen; free of Android for unit tests. */
object GameTaskPlacement {

    /**
     * Whether a game start moves to a task of its own: on a device with a second screen, a start from outside our UI (a shortcut, another app)
     * that would run on top of our library. The emulator is singleTask with the app's affinity, so Android puts such a start into the library's
     * task on the same display; the launcher icon on the other display then brings that whole task, game included, to its display.
     */
    fun startsInOwnTask(hasSecondScreen: Boolean, isTaskRoot: Boolean, isFromOurUi: Boolean): Boolean {
        return hasSecondScreen && !isTaskRoot && !isFromOurUi
    }
}
