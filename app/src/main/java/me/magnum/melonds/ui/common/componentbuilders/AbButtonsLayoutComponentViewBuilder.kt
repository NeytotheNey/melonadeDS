package me.magnum.melonds.ui.common.componentbuilders

import android.content.Context
import android.view.View
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.ui.common.LayoutComponentViewBuilder
import me.magnum.melonds.ui.common.view.RaisedButtonView
import me.magnum.melonds.ui.common.view.RaisedButtons

class AbButtonsLayoutComponentViewBuilder : LayoutComponentViewBuilder() {
    override fun build(context: Context, style: ControllerStyle): View {
        return RaisedButtons.ab(context, style)
    }

    override fun build(context: Context, style: ControllerStyle, spacing: Float, swapped: Boolean): View {
        return RaisedButtons.ab(context, style, spacing, swapped)
    }

    override fun arrangeButtons(view: View, spacing: Float, swapped: Boolean) {
        (view as? RaisedButtonView)?.setParts(RaisedButtons.abParts(spacing, swapped), RaisedButtons.spacedDesignSize(spacing))
    }

    override fun getAspectRatio() = 1f
}
