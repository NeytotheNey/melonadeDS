package me.magnum.melonds.ui.romdetails.model

import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.WidescreenAspect

/** What the Mods tab's widescreen section needs besides the ROM config, all app-wide rather than per ROM. */
data class RomModsUiModel(
    val isWidescreenSupported: Boolean = true,
    val wideLayouts: List<LayoutConfiguration>? = null,
    val defaultWideAspect: WidescreenAspect? = null,
)
