package me.magnum.melonds.ui.emulator.gbamascot

import android.app.ActivityManager
import android.os.Handler
import android.os.SystemClock
import android.view.inspector.WindowInspector
import androidx.core.content.getSystemService
import androidx.lifecycle.Lifecycle
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.ui.emulator.EmulatorActivity

/** Gives the keys back to the task of [activity], also with Settings or a question over the game, when the mascot took them or left them to what was under him. */
internal class GbaMascotFocus(
    private val activity: EmulatorActivity,
    private val handler: Handler,
    private val dualScreenLayoutController: DualScreenLayoutController,
    private val stage: GbaMascotStage,
    private val isGameTopResumed: () -> Boolean,
    private val isGameMoving: () -> Boolean,
) {
    private companion object {
        const val RETRY_MS = 200L
        // One request is not always enough, but this ends if Android keeps refusing
        const val RETRY_END_MS = 1500L
    }

    private var retryEndTime = 0L
    private val takeFocus = Runnable { takeFocusIfLost() }
    private val startCheck = ::check

    init {
        stage.checkFocus = startCheck
        // The mascot of the game before this one may still be closing
        check()
    }

    fun check() {
        retryEndTime = SystemClock.uptimeMillis() + RETRY_END_MS
        handler.removeCallbacks(takeFocus)
        handler.post(takeFocus)
    }

    private fun takeFocusIfLost() {
        val isInFront = isGameInFront()
        val isTaskResumed = dualScreenLayoutController.isTaskResumed(activity.taskId) && !activity.isFinishing
        if (GbaScreenPlacement.takesFocusFromMascot(stage.isInFront, stage.hasJustClosed, isInFront, isTaskResumed, isGameMoving())) {
            runCatching { activity.getSystemService<ActivityManager>()?.moveTaskToFront(activity.taskId, 0) }
                .onFailure { DebugLog.warn("GbaMascot", "Could not take the focus back from the mascot", it) }
        }
        if (isInFront && stage.isGone) {
            stage.onCloseSettled()
        }
        if ((stage.isInFront || stage.hasJustClosed) && SystemClock.uptimeMillis() < retryEndTime) {
            handler.postDelayed(takeFocus, RETRY_MS)
        }
    }

    /** Whether the game or a screen of ours over it is the app in use. */
    private fun isGameInFront(): Boolean {
        if (activity.lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) {
            return isGameTopResumed()
        }
        // Only the emulator tells when it is the top resumed one, so a screen over it goes by its window; the mascot's never has the focus
        return !stage.isInFront && WindowInspector.getGlobalWindowViews().any { it.hasWindowFocus() }
    }

    fun release() {
        handler.removeCallbacks(takeFocus)
        // The next emulator may have its own there already
        if (stage.checkFocus === startCheck) {
            stage.checkFocus = null
        }
    }
}
