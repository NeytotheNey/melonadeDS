package me.magnum.melonds.ui.layouteditor

import me.magnum.melonds.domain.model.Rect

/** A group control's width (at least 1) at scale 1, and the narrowest and widest it can be in the editor. */
data class ScalableWidth(val width: Int, val min: Float, val max: Float)

/** The math for moving and resizing several controls at once, in editor pixels. */
object LayoutEditorGroupMath {

    /** Returns the smallest rect around all of [rects], which can't be empty. */
    fun boundsOf(rects: Collection<Rect>): Rect {
        val left = rects.minOf { it.x }
        val top = rects.minOf { it.y }
        return Rect(left, top, rects.maxOf { it.right } - left, rects.maxOf { it.bottom } - top)
    }

    /** Limits an offset so a group spanning [start] and [length] stays inside [limit], going back in whole [step]s where one fits. */
    fun clampOffset(offset: Int, start: Int, length: Int, limit: Int, step: Int = 1): Int {
        val min = -start
        val max = limit - length - start
        val stepped = when {
            offset < min -> offset + (min - offset + step - 1) / step * step
            offset > max -> offset - (offset - max + step - 1) / step * step
            else -> offset
        }
        // A group bigger than the editor sticks out on the right or bottom
        return if (stepped in min..max) stepped else offset.coerceAtMost(max).coerceAtLeast(min)
    }

    /** Returns [scale] changed by [scaleStep], stopping where the first of [controls] reaches its limit. */
    fun stepScale(scale: Float, scaleStep: Float, controls: List<ScalableWidth>): Float {
        val min = controls.maxOf { it.min / it.width }
        val max = controls.minOf { it.max / it.width }
        val stepped = (scale + scaleStep).coerceAtMost(max).coerceAtLeast(min)
        // No room left in the requested direction
        return if ((stepped - scale) * scaleStep > 0f) stepped else scale
    }
}
