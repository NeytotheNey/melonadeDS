package me.magnum.melonds.ui.common

import androidx.compose.foundation.gestures.BringIntoViewSpec

/** BringIntoViewSpec that always centers the focused item, for horizontal lists under key or controller navigation. */
class CenteredBringIntoViewSpec : BringIntoViewSpec {

    override fun calculateScrollDistance(offset: Float, size: Float, containerSize: Float): Float {
        val itemCenter = offset + size / 2
        val viewportCenter = containerSize / 2
        return itemCenter - viewportCenter
    }
}
