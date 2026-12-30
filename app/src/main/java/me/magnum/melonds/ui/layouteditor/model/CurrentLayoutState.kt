package me.magnum.melonds.ui.layouteditor.model

import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.UILayout

data class CurrentLayoutState(
    val layout: UILayout,
    val orientation: LayoutConfiguration.LayoutOrientation,
    val areButtonsSwapped: Boolean,
    // Goes up with each undo, so the layout is shown again even if it is the one last stored
    val undoCount: Int,
)