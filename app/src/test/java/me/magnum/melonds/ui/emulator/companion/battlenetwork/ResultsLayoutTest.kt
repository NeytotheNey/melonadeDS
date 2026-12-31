package me.magnum.melonds.ui.emulator.companion.battlenetwork

import me.magnum.melonds.ui.emulator.companion.CompanionArea
import me.magnum.melonds.ui.emulator.companion.GridLayout
import me.magnum.melonds.ui.emulator.companion.PlainLayout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ResultsLayoutTest {

    private val sizes = listOf(1280 to 960, 1240 to 1080, 1080 to 1240, 1920 to 1080, 1024 to 768, 640 to 480, 480 to 320, 320 to 240)

    @Test
    fun itHasTheDesignedSizes() {
        val layout = ResultsLayout(1280, 960)
        assertEquals(4, layout.unit)
        assertEquals(CompanionArea(2, 2, 318, 184), layout.mainPanel)
        assertEquals(CompanionArea(2, 188, 318, 238), layout.boxesPanel)
        assertEquals(listOf(CompanionArea(11, 214, 101, 224), CompanionArea(104, 214, 210, 224), CompanionArea(213, 214, 309, 224)), layout.boxes)

        val view = layout.toCompanionLayout()
        assertEquals(CompanionArea(56, 56, 1224, 712), view.map)
        val grid = GridLayout(view, FolderScreen.FORMAT)
        assertEquals(CompanionArea(48, 48, 400, 488), grid.card)
        assertEquals(CompanionArea(64, 128, 384, 408), grid.picture)
        assertEquals(CompanionArea(48, 504, 400, 712), grid.description)
        assertEquals(CompanionArea(420, 48, 1228, 712), grid.cells)
    }

    @Test
    fun thePanelsFillTheViewWithWholePixels() {
        for ((width, height) in sizes) {
            val layout = ResultsLayout(width, height)
            assertTrue(width - layout.unitsWide * layout.unit in 0 until layout.unit)
            assertTrue(height - layout.unitsHigh * layout.unit in 0 until layout.unit)
        }
        assertEquals(4, ResultsLayout(1240, 1080).unit)
    }

    @Test
    fun theLongestValuesFitTheirBoxes() {
        // In pixels of the font: "HP" and "1000/1000", "Zenny" and "999999", "Folder" and "30/30"
        val texts = listOf(16 + 56, 40 + 48, 41 + 36)
        for ((width, height) in sizes) {
            val layout = ResultsLayout(width, height)
            layout.boxes.zip(texts) { box, text -> assertTrue("$width: ${box.width}", box.width - 13 - text >= 2) }
            assertEquals(layout.boxesPanel.left + 9, layout.boxes.first().left)
            assertEquals(layout.boxesPanel.right - 9, layout.boxes.last().right)
            assertEquals(listOf(3, 3), layout.boxes.zipWithNext { box, next -> next.left - box.right })
        }
    }

    @Test
    fun theEmblemCoversOnlyThePanelsEdge() {
        for ((width, height) in sizes) {
            val layout = ResultsLayout(width, height)
            val view = layout.toCompanionLayout()
            // Its 25 lines end above the taller open box and its mark, and it starts under the light edge of the map and the grid
            assertTrue(layout.emblemTop + 25 <= layout.boxes[0].top - 5)
            assertTrue(maxOf(view.map.bottom, view.grid.bottom) + 2 * layout.unit <= layout.emblemTop * layout.unit)
        }
    }

    @Test
    fun theScreensAreAsLargeAsInThePlainLook() {
        for ((width, height) in sizes) {
            val results = ResultsLayout(width, height).toCompanionLayout()
            val plain = PlainLayout(width, height).toCompanionLayout()
            assertTrue(results.map.width >= plain.map.width * 0.99f && results.map.height >= plain.map.height * 0.99f)
            val grid = GridLayout(results, FolderScreen.FORMAT)
            val plainGrid = GridLayout(plain, FolderScreen.FORMAT)
            assertTrue("$width: ${grid.iconScale}", grid.iconScale >= plainGrid.iconScale)
            assertEquals(plainGrid.picture.width, grid.picture.width)
            assertEquals(plainGrid.cardFontPixel, grid.cardFontPixel)
            val cell = grid.getCell(0)
            val plainCell = plainGrid.getCell(0)
            // A pixel less can be from the rounding
            assertTrue(cell.width >= plainCell.width * 0.99f - 1 && cell.height >= plainCell.height * 0.99f - 1)
        }
    }
}
