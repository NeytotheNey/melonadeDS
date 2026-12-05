package me.magnum.melonds.ui.romdetails.model

import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.WidescreenAspect

/**
 * What the Mods tab's widescreen section needs besides the ROM config, both app-wide rather than per ROM.
 *
 * @param isWidescreenSupported Widescreen only works with the OpenGL and Compute renderers, a global setting
 * @param wideLayouts The wide layouts (LayoutConfiguration.isWide) the game can pick as its wide layout, or null until the layouts are read
 * @param defaultWideAspect The global widescreen default a game with no choice of its own follows, or null for off
 */
data class RomModsUiModel(
    val isWidescreenSupported: Boolean = true,
    val wideLayouts: List<LayoutConfiguration>? = null,
    val defaultWideAspect: WidescreenAspect? = null,
)
