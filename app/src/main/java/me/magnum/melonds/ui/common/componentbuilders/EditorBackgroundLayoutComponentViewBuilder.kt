package me.magnum.melonds.ui.common.componentbuilders

import android.content.Context
import android.graphics.drawable.StateListDrawable
import android.view.View
import androidx.core.content.ContextCompat
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.ui.common.LayoutComponentViewBuilder

class EditorBackgroundLayoutComponentViewBuilder(private val baseBuilder: LayoutComponentViewBuilder) : LayoutComponentViewBuilder() {
    override fun build(context: Context, style: ControllerStyle): View {
        return build(context, style, 0f, false)
    }

    override fun build(context: Context, style: ControllerStyle, spacing: Float, swapped: Boolean): View {
        return baseBuilder.build(context, style, spacing, swapped).apply {
            background = StateListDrawable().apply {
                addState(intArrayOf(android.R.attr.state_selected), SelectedBorderDrawable(context))
                addState(intArrayOf(), ContextCompat.getDrawable(context, R.drawable.background_uiview))
            }
        }
    }

    override fun arrangeButtons(view: View, spacing: Float, swapped: Boolean) {
        baseBuilder.arrangeButtons(view, spacing, swapped)
    }

    override fun getAspectRatio() = baseBuilder.getAspectRatio()
}