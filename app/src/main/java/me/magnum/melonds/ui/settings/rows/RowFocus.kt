package me.magnum.melonds.ui.settings.rows

import android.view.ViewTreeObserver
import androidx.recyclerview.widget.RecyclerView

/** Runs [action] once the list has its adapter and is laid out, at once if it already is; a page's preferences reach its list a moment after its view is made. */
internal fun RecyclerView.afterRowsLaidOut(action: () -> Unit) {
    if (adapter != null && isLaidOut && !isLayoutRequested) {
        action()
        return
    }
    viewTreeObserver.addOnGlobalLayoutListener(object : ViewTreeObserver.OnGlobalLayoutListener {
        override fun onGlobalLayout() {
            if (adapter == null) return
            viewTreeObserver.removeOnGlobalLayoutListener(this)
            action()
        }
    })
}
