package me.magnum.melonds.ui.romdetails.model

import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.WidescreenAspect

/** What the Mods tab's widescreen section needs besides the ROM config. */
data class RomModsUiModel(
    val isWidescreenSupported: Boolean = true,
    val wideLayouts: List<LayoutConfiguration>? = null,
    val defaultWideAspect: WidescreenAspect? = null,
    /** Whether EXPAND knows this GBA game; false until its ROM was looked up. */
    val isExpandKnown: Boolean = false,
)
