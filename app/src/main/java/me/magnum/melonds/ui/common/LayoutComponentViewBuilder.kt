package me.magnum.melonds.ui.common

import android.content.Context
import android.view.View
import me.magnum.melonds.domain.model.input.ControllerStyle

abstract class LayoutComponentViewBuilder {
    abstract fun build(context: Context, style: ControllerStyle): View

    /** Builds the view with its buttons already arranged, as [arrangeButtons] would. */
    open fun build(context: Context, style: ControllerStyle, spacing: Float, swapped: Boolean): View {
        return build(context, style).also {
            if (spacing > 0f || swapped) {
                arrangeButtons(it, spacing, swapped)
            }
        }
    }

    /**
     * Spreads out the buttons of a view from [build] by [spacing] from 0 to 1, for which the view must grow to keep their size.
     * With [swapped], A and B trade places, and so do X and Y.
     */
    open fun arrangeButtons(view: View, spacing: Float, swapped: Boolean) {}

    abstract fun getAspectRatio(): Float
}