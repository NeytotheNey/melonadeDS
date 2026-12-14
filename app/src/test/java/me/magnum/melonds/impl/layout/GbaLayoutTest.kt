package me.magnum.melonds.impl.layout

import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenLayout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The default GBA layout, built at a density of 1 so sizes are in dp. */
class GbaLayoutTest {

    private val builder = DefaultLayoutBuilder { it }

    private val gbaComponents = setOf(
        LayoutComponent.TOP_SCREEN,
        LayoutComponent.DPAD,
        LayoutComponent.BUTTONS_AB,
        LayoutComponent.BUTTON_L,
        LayoutComponent.BUTTON_R,
        LayoutComponent.BUTTON_SELECT,
        LayoutComponent.BUTTON_START,
        LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT,
        LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE,
        LayoutComponent.BUTTON_PAUSE,
    )

    @Test
    fun portraitHasTheGbaButtonsOnly() {
        val layout = builder.buildGbaLayout(411, 900, Insets.Zero)

        assertEquals(gbaComponents, layout.components.orEmpty().map { it.component }.toSet())
    }

    @Test
    fun portraitScreenIsThreeByTwoAtTheTop() {
        val layout = builder.buildGbaLayout(411, 900, Insets(0, 24, 0, 0))

        assertEquals(Rect(0, 24, 411, 274), layout.rectOf(LayoutComponent.TOP_SCREEN))
        // L, R and the utility row sit right under the screen
        assertEquals(298, layout.rectOf(LayoutComponent.BUTTON_L).y)
        assertEquals(298, layout.rectOf(LayoutComponent.BUTTON_PAUSE).y)
        assertNoOverlaps(layout)
    }

    @Test
    fun landscapeScreenIsThreeByTwoInTheMiddle() {
        val layout = builder.buildGbaLayout(900, 411, Insets.Zero)

        assertEquals(Rect(142, 0, 616, 411), layout.rectOf(LayoutComponent.TOP_SCREEN))
        // The D-pad and A/B stay beside the screen
        assertFalse(layout.rectOf(LayoutComponent.DPAD).overlaps(layout.rectOf(LayoutComponent.TOP_SCREEN)))
        assertFalse(layout.rectOf(LayoutComponent.BUTTONS_AB).overlaps(layout.rectOf(LayoutComponent.TOP_SCREEN)))
    }

    @Test
    fun fourByThreeScreenIsAsLargeAsFitsWithTheUtilityRowAboveIt() {
        // The Duo's lower panel
        val layout = builder.buildGbaLayout(1280, 960, Insets.Zero)

        val screenRect = layout.rectOf(LayoutComponent.TOP_SCREEN)
        assertEquals(Rect(0, 107, 1280, 853), screenRect)
        listOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT, LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, LayoutComponent.BUTTON_PAUSE).forEach {
            assertFalse("$it is on the picture", layout.rectOf(it).overlaps(screenRect))
        }
    }

    @Test
    fun fourByThreeScreenStaysCenteredWhenTheRowDoesNotFitAbove() {
        // At 3 px per dp the 40 dp row is 120 px, more than the 107 px of both bars together
        val layout = DefaultLayoutBuilder { it * 3 }.buildGbaLayout(1280, 960, Insets.Zero)

        assertEquals(Rect(0, 53, 1280, 853), layout.rectOf(LayoutComponent.TOP_SCREEN))
    }

    private fun ScreenLayout.rectOf(component: LayoutComponent): Rect {
        return components.orEmpty().first { it.component == component }.rect
    }

    private fun assertNoOverlaps(layout: ScreenLayout) {
        val rects = layout.components.orEmpty().map { it.rect }
        rects.forEachIndexed { index, rect ->
            rects.drop(index + 1).forEach { other -> assertTrue("$rect overlaps $other", !rect.overlaps(other)) }
        }
    }
}
