package me.magnum.melonds.ui.settings.rows

import android.view.View
import android.view.ViewTreeObserver
import androidx.recyclerview.widget.RecyclerView

/**
 * Runs [action] once the list has its adapter and is laid out, at once if it already is; a page's preferences reach
 * its list a moment after its view is made. It is dropped if the list leaves the window or gets another adapter first.
 */
internal fun RecyclerView.afterRowsLaidOut(action: () -> Unit) {
    val expectedAdapter = adapter
    if (expectedAdapter != null && isLaidOut && !isLayoutRequested) {
        action()
        return
    }
    val list = this
    val listener = object : ViewTreeObserver.OnGlobalLayoutListener, View.OnAttachStateChangeListener {
        override fun onGlobalLayout() {
            val currentAdapter = adapter
            if (expectedAdapter == null) {
                // A page's preferences reach its list a moment after its view is made
                if (currentAdapter == null) return
            } else if (currentAdapter !== expectedAdapter) {
                // The panel closed, or closed and opened again with new rows, before this layout
                stop()
                return
            }
            stop()
            action()
        }

        override fun onViewAttachedToWindow(view: View) = Unit

        // Still attached here, so this removes the listener from the window's observer, which holds it
        override fun onViewDetachedFromWindow(view: View) = stop()

        fun stop() {
            list.viewTreeObserver.removeOnGlobalLayoutListener(this)
            list.removeOnAttachStateChangeListener(this)
        }
    }
    viewTreeObserver.addOnGlobalLayoutListener(listener)
    addOnAttachStateChangeListener(listener)
}
