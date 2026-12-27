package me.magnum.melonds.ui.emulator.launch

import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.PositionedLayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ExpectedLayoutTest {

    private val size = IntSize(1280, 960)
    private val top = PositionedLayoutComponent(Rect(0, 0, 640, 480), LayoutComponent.TOP_SCREEN)
    private val bottom = PositionedLayoutComponent(Rect(640, 0, 640, 480), LayoutComponent.BOTTOM_SCREEN)

    private fun expected(
        main: List<PositionedLayoutComponent>?,
        second: List<PositionedLayoutComponent>? = null,
        isWide: Boolean = false,
        viewWidth: Int = 0,
        isSwapped: Boolean = false,
        withoutButtons: List<PositionedLayoutComponent>? = main,
    ) = ExpectedLayout(
        layout = UILayout(ScreenLayout(main), ScreenLayout(second)),
        layoutWithoutButtons = UILayout(ScreenLayout(withoutButtons), ScreenLayout(second)),
        softInputBehaviour = SoftInputBehaviour.ALWAYS_VISIBLE,
        isWideLayout = isWide,
        viewWidth = viewWidth,
        areScreensSwapped = isSwapped,
        hasSecondDisplay = second != null,
    )

    @Test
    fun theTopScreenComesFirst() {
        assertEquals(listOf(IntRect(0, 0, 640, 480), IntRect(640, 0, 1280, 480)), expected(listOf(bottom, top)).areas(RomSystem.DS, false, size, null).map { it.rect })
        assertEquals(listOf(IntRect(640, 0, 1280, 480), IntRect(0, 0, 640, 480)), expected(listOf(bottom, top), isSwapped = true).areas(RomSystem.DS, false, size, null).map { it.rect })
    }

    @Test
    fun eachScreenIsOnItsDisplay() {
        val layout = expected(listOf(top), listOf(bottom.copy(rect = Rect(0, 0, 1280, 960))))

        val areas = layout.areas(RomSystem.DS, false, size, size)

        assertEquals(listOf(LaunchArea(LaunchDisplay.MAIN, IntRect(0, 0, 640, 480)), LaunchArea(LaunchDisplay.SECOND, IntRect(0, 0, 1280, 960))), areas)
    }

    @Test
    fun twoDisplaysHaveToBeThereAndLaidOut() {
        val layout = expected(listOf(top), listOf(bottom))

        // The presentation is gone, or one of the two has no size yet: half a card would go to one display
        assertTrue(layout.areas(RomSystem.DS, false, size, null).isEmpty())
        assertTrue(layout.areas(RomSystem.DS, false, IntSize.Zero, size).isEmpty())
        assertTrue(layout.areas(RomSystem.DS, false, size, IntSize(1280, 0)).isEmpty())
        assertTrue(expected(listOf(top, bottom)).areas(RomSystem.DS, false, size, size).isEmpty())
    }

    @Test
    fun hiddenButtonsGiveTheirRoomToTheGbaPicture() {
        val large = PositionedLayoutComponent(Rect(0, 0, 1280, 960), LayoutComponent.TOP_SCREEN)
        val layout = expected(listOf(top), withoutButtons = listOf(large))

        assertEquals(640, layout.areas(RomSystem.GBA, false, size, null).single().rect.width)
        assertEquals(1280, layout.areas(RomSystem.GBA, true, size, null).single().rect.width)
    }

    @Test
    fun aGbaGameTakesItsShapeInTheTopScreensPlace() {
        val areas = expected(listOf(top, bottom)).areas(RomSystem.GBA, false, size, null)

        assertEquals(listOf(IntRect(0, 27, 640, 453)), areas.map { it.rect })
    }

    @Test
    fun anExpandedGbaGameFillsTheTopScreensPlace() {
        val areas = expected(listOf(top)).copy(isGbaExpanded = true).areas(RomSystem.GBA, false, size, null)

        assertEquals(listOf(IntRect(0, 0, 640, 480)), areas.map { it.rect })
    }

    @Test
    fun aGbaGamesScreenIsOnWhicheverDisplayHasIt() {
        assertEquals(top.rect, UILayout(ScreenLayout(listOf(top)), ScreenLayout()).gbaScreenRect)
        assertEquals(top.rect, UILayout(ScreenLayout(emptyList()), ScreenLayout(listOf(top))).gbaScreenRect)
        assertEquals(null, UILayout(ScreenLayout(listOf(bottom)), ScreenLayout()).gbaScreenRect)
    }

    @Test
    fun aWideLayoutKeepsTheFramesShape() {
        val wide = expected(listOf(top.copy(rect = Rect(0, 0, 1280, 960))), isWide = true, viewWidth = 384)

        assertEquals(IntRect(0, 160, 1280, 800), wide.areas(RomSystem.DS, false, size, null).single().rect)
    }

    @Test
    fun aWindowThatIsNotLaidOutHasNoScreens() {
        assertTrue(expected(listOf(top, bottom)).areas(RomSystem.DS, false, IntSize.Zero, null).isEmpty())
        assertTrue(expected(null).areas(RomSystem.DS, false, size, null).isEmpty())
    }
}
