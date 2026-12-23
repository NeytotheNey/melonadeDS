package me.magnum.melonds.ui.romlist

import android.app.Activity
import android.os.Build
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsAnimation
import androidx.annotation.RequiresApi

/** Whether a window was ever on another display than [firstDisplay]. */
internal class DisplayMoves(firstDisplay: Int?) {
    private var display = firstDisplay

    /** Stays true after a move back, as the window may still go on with the insets of the display before. */
    var wasMoved = false
        private set

    /** Takes the display the window is on now. */
    fun update(newDisplay: Int?) {
        if (newDisplay != display) wasMoved = true
        display = newDisplay
    }
}

/** Gives [content] the bars of the display it is on after its task moved there, as the window can go on with those of the one it left; a window that never moves keeps its insets untouched. */
@RequiresApi(Build.VERSION_CODES.R)
internal class OwnDisplayInsets(private val activity: Activity, private val content: View) {
    private val moves = DisplayMoves(activity.display?.displayId)
    private var ownInsets: WindowInsets? = null

    init {
        content.setOnApplyWindowInsetsListener { _, insets ->
            readOwnInsets()
            withOwnBars(insets)
        }
        // The keyboard's animation hands the window's insets down past the listener, frame by frame
        content.setWindowInsetsAnimationCallback(object : WindowInsetsAnimation.Callback(DISPATCH_MODE_CONTINUE_ON_SUBTREE) {
            override fun onProgress(insets: WindowInsets, runningAnimations: List<WindowInsetsAnimation>) = withOwnBars(insets)
        })
    }

    /** To be called on a configuration change and on a resume, as a move between displays of the same configuration brings only the latter. */
    fun checkDisplay() {
        // Posted, as right after a move the activity can still report the old display
        content.post {
            val before = ownInsets
            readOwnInsets()
            if (ownInsets != before) content.requestApplyInsets()
        }
    }

    private fun readOwnInsets() {
        moves.update(activity.display?.displayId)
        if (moves.wasMoved) ownInsets = activity.windowManager.currentWindowMetrics.windowInsets
    }

    private fun withOwnBars(insets: WindowInsets): WindowInsets {
        val own = ownInsets ?: return insets
        val builder = WindowInsets.Builder(insets)
        for (bar in intArrayOf(WindowInsets.Type.statusBars(), WindowInsets.Type.navigationBars(), WindowInsets.Type.displayCutout())) {
            builder.setInsets(bar, own.getInsets(bar))
        }
        return builder.build()
    }
}
