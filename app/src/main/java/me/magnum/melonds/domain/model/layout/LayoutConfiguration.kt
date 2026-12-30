package me.magnum.melonds.domain.model.layout

import me.magnum.melonds.domain.model.rom.RomSystem
import java.util.UUID

data class LayoutConfiguration(
    val id: UUID?,
    val name: String?,
    val type: LayoutType,
    val orientation: LayoutOrientation,
    val useCustomOpacity: Boolean,
    val opacity: Int,
    val layoutVariants: Map<UILayoutVariant, UILayout>,
    val system: RomSystem = RomSystem.DS,
    // On the on-screen buttons of every variant, A and B trade places, and so do X and Y
    val areButtonsSwapped: Boolean = false,
) {

    // True when any saved variant has a widescreen ratio
    val isWide get() = layoutVariants.values.any { it.wideAspect != null }

    // The ratio all of its wide variants share, or null if it has none or they differ
    val commonWideAspect get() = layoutVariants.values.mapNotNull { it.wideAspect }.distinct().singleOrNull()

    companion object {
        val DEFAULT_ID = UUID(0, 0)
        val DEFAULT_GBA_ID = UUID(0, 1)

        fun defaultId(system: RomSystem): UUID {
            return when (system) {
                RomSystem.DS -> DEFAULT_ID
                RomSystem.GBA -> DEFAULT_GBA_ID
            }
        }

        fun newCustom(system: RomSystem): LayoutConfiguration {
            return LayoutConfiguration(
                id = null,
                name = null,
                type = LayoutType.CUSTOM,
                orientation = LayoutOrientation.FOLLOW_SYSTEM,
                useCustomOpacity = false,
                opacity = 50,
                layoutVariants = emptyMap(),
                system = system,
            )
        }
    }

    // Empty constructor to include defaults that help in migrations
    constructor() : this(null, null, LayoutType.CUSTOM, LayoutOrientation.FOLLOW_SYSTEM, false, 50, emptyMap())

    enum class LayoutType {
        DEFAULT,
        CUSTOM
    }

    enum class LayoutOrientation {
        FOLLOW_SYSTEM,
        PORTRAIT,
        LANDSCAPE
    }
}