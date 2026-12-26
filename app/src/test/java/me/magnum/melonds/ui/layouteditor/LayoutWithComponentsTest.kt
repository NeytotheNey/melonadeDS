package me.magnum.melonds.ui.layouteditor

import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.layout.BackgroundMode
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.domain.model.layout.PositionedLayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.UILayoutVariant
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.ui.Orientation
import org.junit.Assert.assertEquals
import org.junit.Test
import java.util.UUID

class LayoutWithComponentsTest {

    private val variant = UILayoutVariant(
        Point(900, 411),
        Insets.Zero,
        Orientation.LANDSCAPE,
        emptyList(),
        LayoutDisplayPair(LayoutDisplay(LayoutDisplay.DEFAULT_DISPLAY_ID, LayoutDisplay.Type.BUILT_IN, 900, 411), null),
    )
    private val main = ScreenLayout(UUID.randomUUID(), BackgroundMode.STRETCH, componentsAt(10))
    private val secondary = ScreenLayout(UUID.randomUUID(), BackgroundMode.STRETCH, componentsAt(20))
    private val shown = UILayout(main, secondary)
    private val configuration = LayoutConfiguration.newCustom(RomSystem.DS)

    private fun componentsAt(x: Int) = listOf(PositionedLayoutComponent(Rect(x, 0, 50, 50), LayoutComponent.DPAD))

    @Test
    fun aVariantWithoutItsOwnLayoutKeepsTheRestOfTheShownOne() {
        val changed = configuration.withComponents(variant, shown, componentsAt(30), null)

        assertEquals(UILayout(main.copy(components = componentsAt(30)), secondary), changed.layoutVariants[variant])
    }

    @Test
    fun aStoredLayoutIsUsedInsteadOfTheShownOne() {
        val stored = configuration.copy(layoutVariants = mapOf(variant to shown))
        val changed = stored.withComponents(variant, UILayout(ScreenLayout(), ScreenLayout()), null, componentsAt(30))

        assertEquals(UILayout(main, secondary.copy(components = componentsAt(30))), changed.layoutVariants[variant])
    }

    @Test
    fun theShownComponentsAreNoChange() {
        assertEquals(configuration, configuration.withComponents(variant, shown, componentsAt(10), null))
        assertEquals(configuration, configuration.withComponents(variant, shown, null, null))
    }
}
