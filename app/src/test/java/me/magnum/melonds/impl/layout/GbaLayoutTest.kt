package me.magnum.melonds.impl.layout

import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenLayout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs

/** The default GBA layout, built at a density of 1 so sizes are in dp. */
class GbaLayoutTest {

    private val builder = DefaultLayoutBuilder { it }
    // The Pixel 8's 420 dpi
    private val pixel8Builder = DefaultLayoutBuilder { it * 2.625f }
    private val duoBuilder = DefaultLayoutBuilder { it * 2.30625f }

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
        val layout = builder.buildGbaLayout(411, 900, Insets.Zero, false)

        assertEquals(gbaComponents, layout.components.orEmpty().map { it.component }.toSet())
    }

    @Test
    fun portraitScreenIsThreeByTwoAtTheTop() {
        val layout = builder.buildGbaLayout(411, 900, Insets(0, 24, 0, 0), false)

        assertEquals(Rect(0, 24, 411, 274), layout.rectOf(LayoutComponent.TOP_SCREEN))
        // L, R and the utility row sit right under the screen
        assertEquals(298, layout.rectOf(LayoutComponent.BUTTON_L).y)
        assertEquals(298, layout.rectOf(LayoutComponent.BUTTON_PAUSE).y)
        assertNoOverlaps(layout)
    }

    @Test
    fun landscapeScreenIsThreeByTwoInTheMiddle() {
        val layout = builder.buildGbaLayout(900, 411, Insets.Zero, false)

        assertEquals(Rect(142, 0, 616, 411), layout.rectOf(LayoutComponent.TOP_SCREEN))
        // The D-pad and A/B stay in the columns beside the screen
        assertFalse(layout.rectOf(LayoutComponent.DPAD).overlaps(layout.rectOf(LayoutComponent.TOP_SCREEN)))
        assertFalse(layout.rectOf(LayoutComponent.BUTTONS_AB).overlaps(layout.rectOf(LayoutComponent.TOP_SCREEN)))
    }

    @Test
    fun fourByThreeScreenHasTheButtonsBelowThePicture() {
        // The Duo's lower panel
        val layout = builder.buildGbaLayout(1280, 960, Insets.Zero, false)

        assertEquals(Rect(62, 0, 1155, 770), layout.rectOf(LayoutComponent.TOP_SCREEN))
        assertNoOverlaps(layout)
    }

    @Test
    fun anAreaTooSmallForBothKeepsAPlayablePictureUnderTheButtons() {
        // At 3 px per dp a picture off the buttons would be under half the width
        val layout = DefaultLayoutBuilder { it * 3 }.buildGbaLayout(1280, 960, Insets.Zero, false)

        assertEquals(Rect(0, 53, 1280, 853), layout.rectOf(LayoutComponent.TOP_SCREEN))
    }

    @Test
    fun pixel8PortraitHasTheFullWidthPictureAtTheTop() {
        val layout = pixel8Builder.buildGbaLayout(1080, 2400, Insets(0, 132, 0, 0), false)

        assertEquals(Rect(0, 132, 1080, 720), layout.rectOf(LayoutComponent.TOP_SCREEN))
        assertNoOverlaps(layout)
    }

    @Test
    fun pixel8LandscapeHasTheButtonsInColumnsBesideThePicture() {
        val layout = pixel8Builder.buildGbaLayout(2400, 1080, Insets(132, 0, 0, 0), false)

        assertEquals(Rect(499, 29, 1534, 1022), layout.rectOf(LayoutComponent.TOP_SCREEN))
        val leftColumn = Rect(132, 0, 367, 1080)
        listOf(LayoutComponent.BUTTON_L, LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT, LayoutComponent.BUTTON_PAUSE, LayoutComponent.BUTTON_SELECT, LayoutComponent.DPAD).forEach {
            assertTrue("$it is not in the left column", leftColumn.contains(layout.rectOf(it)))
        }
        val rightColumn = Rect(2033, 0, 367, 1080)
        listOf(LayoutComponent.BUTTON_R, LayoutComponent.BUTTON_START, LayoutComponent.BUTTONS_AB).forEach {
            assertTrue("$it is not in the right column", rightColumn.contains(layout.rectOf(it)))
        }
        assertNoOverlaps(layout)
    }

    @Test
    fun nearSquareFoldableHasTheButtonsBelowThePicture() {
        val layout = pixel8Builder.buildGbaLayout(2184, 1968, Insets.Zero, false)

        assertEquals(Rect(0, 0, 2184, 1456), layout.rectOf(LayoutComponent.TOP_SCREEN))
        assertNoOverlaps(layout)
    }

    @Test
    fun duoMainDisplayHasTheButtonsInColumns() {
        val layout = duoBuilder.buildGbaLayout(1920, 1080, Insets.Zero, false)

        assertEquals(Rect(322, 115, 1276, 850), layout.rectOf(LayoutComponent.TOP_SCREEN))
        assertNoOverlaps(layout)
    }

    @Test
    fun withTheButtonsHiddenTheDuoMainDisplayHasTheFullPictureAndTheUtilityButtonsBesideIt() {
        val layout = duoBuilder.buildGbaLayout(1920, 1080, Insets.Zero, true)

        assertEquals(Rect(150, 0, 1620, 1080), layout.rectOf(LayoutComponent.TOP_SCREEN))
        // The column starts where the shown layout has the controls toggle
        assertEquals(Rect(14, 556, 92, 92), layout.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT))
        assertEquals(Rect(14, 758, 92, 92), layout.rectOf(LayoutComponent.BUTTON_PAUSE))
    }

    @Test
    fun withTheButtonsHiddenPixel8LandscapeHasTheFullPicture() {
        val layout = pixel8Builder.buildGbaLayout(2400, 1080, Insets(132, 0, 0, 0), true)

        assertEquals(Rect(456, 0, 1620, 1080), layout.rectOf(LayoutComponent.TOP_SCREEN))
    }

    @Test
    fun hidingTheButtonsKeepsTheControlsToggleInPlace() {
        // Pixel 8, the emulator's cover screen, the Duo's main display and lower panel, a 4:3 tablet, a foldable with a status bar
        val cases = listOf(
            Triple(pixel8Builder, 2400 to 1080, Insets(132, 0, 0, 0)),
            Triple(DefaultLayoutBuilder { it * 2.425f }, 2364 to 1080, Insets(152, 0, 0, 0)),
            Triple(duoBuilder, 1920 to 1080, Insets.Zero),
            Triple(duoBuilder, 1280 to 960, Insets.Zero),
            Triple(DefaultLayoutBuilder { it * 2 }, 2048 to 1536, Insets.Zero),
            Triple(pixel8Builder, 2184 to 1968, Insets(0, 110, 0, 0)),
        )
        cases.forEach { (builder, size, insets) ->
            val shown = builder.buildGbaLayout(size.first, size.second, insets, false)
            val hidden = builder.buildGbaLayout(size.first, size.second, insets, true)

            assertTrue("$size: the picture did not grow", hidden.rectOf(LayoutComponent.TOP_SCREEN).width > shown.rectOf(LayoutComponent.TOP_SCREEN).width)
            assertEquals("$size", shown.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT), hidden.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT))
        }
    }

    @Test
    fun withTheButtonsHiddenAFullWidthPictureStaysAsItIs() {
        listOf(Triple(1080, 2400, Insets(0, 132, 0, 0)), Triple(2184, 1968, Insets.Zero)).forEach { (width, height, insets) ->
            assertEquals(pixel8Builder.buildGbaLayout(width, height, insets, false), pixel8Builder.buildGbaLayout(width, height, insets, true))
        }
    }

    @Test
    fun withTheButtonsHiddenAFourByThreeScreenHasTheUtilityRowBelowThePicture() {
        val layout = duoBuilder.buildGbaLayout(1280, 960, Insets.Zero, true)

        assertEquals(Rect(0, 0, 1280, 853), layout.rectOf(LayoutComponent.TOP_SCREEN))
        assertEquals(Rect(493, 853, 92, 92), layout.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT))
        assertEquals(Rect(695, 853, 92, 92), layout.rectOf(LayoutComponent.BUTTON_PAUSE))
    }

    @Test
    fun duoLowerPanelHasSelectAndStartBetweenThePictureAndTheUtilityRow() {
        val layout = duoBuilder.buildGbaLayout(1280, 960, Insets.Zero, false)

        assertEquals(Rect(248, 0, 784, 522), layout.rectOf(LayoutComponent.TOP_SCREEN))
        assertEquals(Rect(493, 853, 92, 92), layout.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT))
        assertEquals(Rect(544, 752, 92, 92), layout.rectOf(LayoutComponent.BUTTON_SELECT))
        assertEquals(Rect(0, 522, 115, 115), layout.rectOf(LayoutComponent.BUTTON_L))
        assertNoOverlaps(layout)
    }

    @Test
    fun aFourByThreeTabletHasSelectAndStartBelowTheUtilityRow() {
        val layout = DefaultLayoutBuilder { it * 2 }.buildGbaLayout(2048, 1536, Insets.Zero, false)

        assertEquals(1365, layout.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT).y)
        assertEquals(1456, layout.rectOf(LayoutComponent.BUTTON_SELECT).y)
        assertNoOverlaps(layout)
    }

    @Test
    fun aShortLandscapeWindowKeepsAPlayablePictureUnderTheButtons() {
        // Pixel 8 split screen: the left column needs 278 dp, more than these heights
        listOf(540 to Rect(861, 0, 810, 540), 720 to Rect(726, 0, 1080, 720)).forEach { (height, screenRect) ->
            val insets = Insets(132, 0, 0, 0)
            val layout = pixel8Builder.buildGbaLayout(2400, height, insets, false)

            assertEquals(screenRect, layout.rectOf(LayoutComponent.TOP_SCREEN))
            val safeArea = Rect(132, 0, 2268, height)
            layout.components.orEmpty().forEach { assertTrue("$height: ${it.component} is outside the safe area", safeArea.contains(it.rect)) }
            assertFalse(layout.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT).overlaps(layout.rectOf(LayoutComponent.BUTTON_L)))
        }
    }

    @Test
    fun withTheButtonsHiddenAWindowTooLowForTheUtilityColumnKeepsTheUtilityButtonsInIt() {
        val layout = builder.buildGbaLayout(400, 100, Insets.Zero, true)

        val window = Rect(0, 0, 400, 100)
        listOf(LayoutComponent.TOP_SCREEN, LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT, LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, LayoutComponent.BUTTON_PAUSE).forEach {
            assertTrue("$it is outside the window", window.contains(layout.rectOf(it)))
        }
    }

    @Test
    fun anExpandedPictureTakesAllTheRoomAboveTheButtonsOrAllOfALongLandscapeScreen() {
        val portrait = pixel8Builder.buildGbaLayout(1080, 2400, Insets(0, 132, 0, 0), false, isExpanded = true)
        assertEquals(Rect(0, 132, 1080, 1770), portrait.rectOf(LayoutComponent.TOP_SCREEN))
        assertEquals(1902, portrait.rectOf(LayoutComponent.BUTTON_L).y)
        assertNoOverlaps(portrait)

        // The buttons stay where they are without EXPAND
        val landscape = pixel8Builder.buildGbaLayout(2400, 1080, Insets(132, 0, 0, 0), false, isExpanded = true)
        val plainLandscape = pixel8Builder.buildGbaLayout(2400, 1080, Insets(132, 0, 0, 0), false)
        assertEquals(Rect(132, 0, 2268, 1080), landscape.rectOf(LayoutComponent.TOP_SCREEN))
        assertEquals(plainLandscape.components.orEmpty().drop(1), landscape.components.orEmpty().drop(1))

        // On 16:9 the buttons would lie over the first 32 to 40 columns of the game's own screen, so the picture stays between them
        listOf(pixel8Builder.buildGbaLayout(1920, 1080, Insets.Zero, false, isExpanded = true), DefaultLayoutBuilder { it * 2f }.buildGbaLayout(1280, 720, Insets.Zero, false, isExpanded = true)).forEach {
            val screen = it.rectOf(LayoutComponent.TOP_SCREEN)
            assertEquals(it.rectOf(LayoutComponent.DPAD).right, screen.x)
            assertEquals(it.rectOf(LayoutComponent.BUTTONS_AB).x, screen.right)
            assertNoOverlaps(it)
        }

        val nearSquare = pixel8Builder.buildGbaLayout(2184, 1968, Insets.Zero, false, isExpanded = true)
        assertEquals(Rect(0, 0, 2184, 1470), nearSquare.rectOf(LayoutComponent.TOP_SCREEN))
        assertNoOverlaps(nearSquare)

        val duoLowerPanel = duoBuilder.buildGbaLayout(1280, 960, Insets.Zero, false, isExpanded = true)
        assertEquals(Rect(0, 0, 1280, 523), duoLowerPanel.rectOf(LayoutComponent.TOP_SCREEN))
        assertNoOverlaps(duoLowerPanel)
    }

    @Test
    fun withTheButtonsHiddenAnExpandedPictureFillsTheSafeAreaAndTheToggleStays() {
        val cases = listOf(
            Triple(1080, 2400, Insets(0, 132, 0, 0)),
            Triple(2400, 1080, Insets(132, 0, 0, 0)),
            Triple(2184, 1968, Insets(0, 110, 0, 0)),
            Triple(2400, 540, Insets(132, 0, 0, 0)),
        )
        cases.forEach { (width, height, insets) ->
            val shown = pixel8Builder.buildGbaLayout(width, height, insets, false, isExpanded = true)
            val hidden = pixel8Builder.buildGbaLayout(width, height, insets, true, isExpanded = true)

            assertEquals(Rect(insets.left, insets.top, width - insets.left, height - insets.top), hidden.rectOf(LayoutComponent.TOP_SCREEN))
            assertEquals(shown.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT), hidden.rectOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT))
        }
    }

    @Test
    fun theUtilityRowOfAnExpandedPictureIsAtTheBottomEdgeShownAndHidden() {
        val utilityRow = listOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT, LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, LayoutComponent.BUTTON_PAUSE)
        listOf(
            duoBuilder.buildGbaLayout(1280, 960, Insets.Zero, false, isExpanded = true) to duoBuilder.buildGbaLayout(1280, 960, Insets.Zero, true, isExpanded = true),
            pixel8Builder.buildGbaLayout(1080, 2400, Insets(0, 132, 0, 0), false, isExpanded = true) to
                pixel8Builder.buildGbaLayout(1080, 2400, Insets(0, 132, 0, 0), true, isExpanded = true),
        ).forEach { (shown, hidden) ->
            val bottom = shown.rectOf(LayoutComponent.DPAD).bottom
            utilityRow.forEach {
                assertEquals(bottom, shown.rectOf(it).bottom)
                assertEquals(shown.rectOf(it), hidden.rectOf(it))
            }
            // No two buttons, nor one and the picture
            assertNoOverlaps(shown)
        }

        // Too narrow for the row between the D-pad and A/B: it stays above them
        val narrow = pixel8Builder.buildGbaLayout(1040, 2400, Insets.Zero, false, isExpanded = true)
        assertEquals(narrow.rectOf(LayoutComponent.BUTTON_L).y, narrow.rectOf(LayoutComponent.BUTTON_PAUSE).y)
        assertNoOverlaps(narrow)
    }

    @Test
    fun noButtonIsOnThePictureAndAllAreInTheSafeArea() {
        val cases = listOf(
            Triple(1080, 2400, Insets(0, 132, 0, 0)),
            Triple(2400, 1080, Insets(132, 0, 0, 0)),
            Triple(2400, 1080, Insets(0, 0, 132, 0)),
            Triple(2184, 1968, Insets(0, 110, 0, 0)),
            Triple(1968, 2184, Insets(0, 110, 0, 0)),
            Triple(1920, 1080, Insets.Zero),
        )
        // With the game's buttons hidden, only the utility buttons show
        val shownWhenHidden = setOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT, LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, LayoutComponent.BUTTON_PAUSE)
        cases.forEach { (width, height, insets) ->
            listOf(false, true).forEach { areGameButtonsHidden ->
                val layout = pixel8Builder.buildGbaLayout(width, height, insets, areGameButtonsHidden)
                val screenRect = layout.rectOf(LayoutComponent.TOP_SCREEN)
                val safeArea = Rect(insets.left, insets.top, width - insets.left - insets.right, height - insets.top - insets.bottom)
                val case = "${width}x$height, hidden $areGameButtonsHidden"
                assertTrue("$case: $screenRect is not 3:2", abs(screenRect.width - screenRect.height * 1.5f) <= 1.5f)
                layout.components.orEmpty().forEach {
                    assertTrue("$case: ${it.component} is outside the safe area", safeArea.contains(it.rect))
                    if (it.component != LayoutComponent.TOP_SCREEN && (!areGameButtonsHidden || it.component in shownWhenHidden)) {
                        assertFalse("$case: ${it.component} is on the picture", it.rect.overlaps(screenRect))
                    }
                }
            }
        }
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
