package me.magnum.melonds.ui.emulator.companion

import me.magnum.melonds.ui.emulator.companion.battlenetwork.FolderScreen
import me.magnum.melonds.ui.emulator.companion.battlenetwork.ResultsLayout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CompanionLayoutTest {

    private val layout = PlainLayout(1280, 960).toCompanionLayout()
    private val grid = GridLayout(layout, FolderScreen.FORMAT)
    private val sizes = listOf(1280 to 960, 1240 to 1080, 1080 to 1240, 1024 to 768, 1920 to 1080, 640 to 480)
    private val looks = listOf({ width: Int, height: Int -> PlainLayout(width, height).toCompanionLayout() }, { width, height -> ResultsLayout(width, height).toCompanionLayout() })

    private fun forEachLayout(check: (width: Int, height: Int, layout: CompanionLayout) -> Unit) {
        looks.forEach { createLayout -> sizes.forEach { (width, height) -> check(width, height, createLayout(width, height)) } }
    }

    @Test
    fun theFolderScreenHasItsDesignedSizes() {
        assertEquals(CompanionArea(48, 48, 400, 488), grid.card)
        assertEquals(CompanionArea(64, 128, 384, 408), grid.picture)
        assertEquals(CompanionArea(48, 504, 400, 716), grid.description)
        assertEquals(CompanionArea(420, 48, 1232, 716), grid.cells)
        assertEquals(5, grid.iconScale)
        assertEquals(3, layout.fontPixel)
        assertEquals(3, grid.cardFontPixel)
    }

    @Test
    fun aTouchOnACellFindsItsSlot() {
        forEachLayout { _, _, layout ->
            val grid = GridLayout(layout, FolderScreen.FORMAT)
            for (slot in 0 until FolderScreen.FORMAT.size) {
                val cell = grid.getCell(slot)
                assertEquals(slot, grid.findCell(cell.centerX, cell.centerY))
                assertEquals(slot, grid.findCell(cell.left + 1f, cell.top + 1f))
                assertEquals(slot, grid.findCell(cell.right - 1f, cell.bottom - 1f))
            }
        }
    }

    @Test
    fun aTouchBesideTheChipsFindsNone() {
        assertNull(grid.findCell(grid.card.centerX, grid.card.centerY))
        assertNull(grid.findCell(grid.cells.right.toFloat(), 100f))
        assertNull(grid.findCell(800f, grid.cells.bottom.toFloat()))
        assertEquals(29, grid.findCell(grid.cells.right - 0.01f, grid.cells.bottom - 0.01f))
    }

    @Test
    fun aTouchFindsTheThirdBoxOnlyOnItsPartOfThePanel() {
        forEachLayout { width, height, layout ->
            val (hp, zenny, folder) = layout.boxes
            assertEquals(2, layout.findBox(folder.centerX, folder.centerY))
            assertEquals(2, layout.findBox(width - 1f, height - 1f))
            assertEquals(0, layout.findBox(1f, height - 1f))
            assertEquals(1, layout.findBox(zenny.centerX, zenny.centerY))
            assertNull(layout.findBox(hp.centerX, layout.boxesPanel.top - 1f))
            assertNotEquals(2, layout.findBox(hp.centerX, hp.centerY))
            assertNotEquals(2, layout.findBox(zenny.right - 1f, zenny.centerY))
            assertNotEquals(2, layout.findBox(folder.centerX, layout.map.bottom.toFloat()))
        }
    }

    @Test
    fun theCloseButtonsCornerInTheFolderHasNoChip() {
        forEachLayout { width, _, layout ->
            // 48 dp at 2 pixels each, and more on the larger ones
            val buttonSize = width / 10f
            assertNull(GridLayout(layout, FolderScreen.FORMAT).findCell(buttonSize, buttonSize))
        }
    }

    @Test
    fun everythingFitsAtOtherSizes() {
        forEachLayout { _, _, layout ->
            val grid = GridLayout(layout, FolderScreen.FORMAT)
            // Three lines of text
            assertTrue(grid.description.height >= layout.px(48f))
            assertTrue(grid.description.bottom < layout.boxesPanel.top)
            assertEquals(grid.cells.bottom, grid.description.bottom)
            val cell = grid.getCell(FolderScreen.FORMAT.size - 1)
            assertTrue(cell.right < grid.cells.right && cell.bottom < grid.cells.bottom)
            assertTrue(grid.iconScale * FolderScreen.FORMAT.iconSize < minOf(cell.width, cell.height))
            assertTrue(layout.boxes.last().right < layout.boxesPanel.right)
        }
    }

    @Test
    fun theLongestNameFitsItsCardInSmallViewsToo() {
        for (createLayout in looks) {
            for ((width, height) in sizes + listOf(480 to 320, 320 to 240)) {
                val grid = GridLayout(createLayout(width, height), FolderScreen.FORMAT)
                val nameEnd = grid.picture.left + FolderScreen.FORMAT.nameWidth * grid.cardFontPixel
                assertTrue(nameEnd < grid.card.right && grid.card.right < grid.cells.left)
                assertEquals(width > 480, grid.isUsedBesideName)
            }
        }
    }

    @Test
    fun aViewWithoutASizeIsNoProblem() {
        looks.forEach { createLayout -> assertNull(GridLayout(createLayout(0, 0), FolderScreen.FORMAT).findCell(0f, 0f)) }
    }
}
