package me.magnum.melonds.ui.emulator.gbamascot

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class GbaCompanionLayoutTest {

    private val layout = GbaCompanionLayout(1280, 960)
    private val sizes = listOf(1280 to 960, 1240 to 1080, 1080 to 1240, 1024 to 768, 1920 to 1080, 640 to 480)

    @Test
    fun theFolderScreenHasItsDesignedSizes() {
        assertEquals(GbaCompanionArea(48, 48, 400, 488), layout.card)
        assertEquals(GbaCompanionArea(64, 128, 384, 408), layout.picture)
        assertEquals(GbaCompanionArea(48, 504, 400, 716), layout.description)
        assertEquals(GbaCompanionArea(420, 48, 1232, 716), layout.chips)
        assertEquals(5, layout.iconScale)
        assertEquals(3, layout.fontPixel)
        assertEquals(3, layout.cardFontPixel)
    }

    @Test
    fun aTouchOnACellFindsItsSlot() {
        for ((width, height) in sizes) {
            val layout = GbaCompanionLayout(width, height)
            for (slot in 0 until GbaCompanionFolder.SIZE) {
                val cell = layout.getCell(slot)
                assertEquals(slot, layout.findSlot(cell.centerX, cell.centerY))
                assertEquals(slot, layout.findSlot(cell.left + 1f, cell.top + 1f))
                assertEquals(slot, layout.findSlot(cell.right - 1f, cell.bottom - 1f))
            }
        }
    }

    @Test
    fun aTouchBesideTheChipsFindsNone() {
        assertNull(layout.findSlot(layout.card.centerX, layout.card.centerY))
        assertNull(layout.findSlot(layout.chips.right.toFloat(), 100f))
        assertNull(layout.findSlot(800f, layout.chips.bottom.toFloat()))
        assertEquals(29, layout.findSlot(layout.chips.right - 0.01f, layout.chips.bottom - 0.01f))
    }

    @Test
    fun onlyTheThirdBoxIsTheFolders() {
        for ((width, height) in sizes) {
            val layout = GbaCompanionLayout(width, height)
            val (hp, zenny, folder) = layout.boxes
            assertTrue(layout.isFolderBox(folder.centerX, folder.centerY))
            assertTrue(layout.isFolderBox(width - 1f, height - 1f))
            assertFalse(layout.isFolderBox(hp.centerX, hp.centerY))
            assertFalse(layout.isFolderBox(zenny.right - 1f, zenny.centerY))
            assertFalse(layout.isFolderBox(folder.centerX, layout.mainPanel.bottom.toFloat()))
        }
    }

    @Test
    fun theCloseButtonsCornerInTheFolderHasNoChip() {
        for ((width, height) in sizes) {
            // 48 dp at 2 pixels each, and more on the larger ones
            val buttonSize = width / 10f
            assertNull(GbaCompanionLayout(width, height).findSlot(buttonSize, buttonSize))
        }
    }

    @Test
    fun everythingFitsAtOtherSizes() {
        for ((width, height) in sizes) {
            val layout = GbaCompanionLayout(width, height)
            // Three lines of text
            assertTrue(layout.description.height >= layout.px(48f))
            assertTrue(layout.description.bottom < layout.mainPanel.bottom)
            assertEquals(layout.chips.bottom, layout.description.bottom)
            val cell = layout.getCell(GbaCompanionFolder.SIZE - 1)
            assertTrue(cell.right < layout.chips.right && cell.bottom < layout.chips.bottom)
            assertTrue(layout.iconScale * GbaCompanionLayout.ICON_SIZE < minOf(cell.width, cell.height))
            assertTrue(layout.boxes.last().right < layout.statsPanel.right)
        }
    }

    @Test
    fun aViewWithoutASizeIsNoProblem() {
        assertNull(GbaCompanionLayout(0, 0).findSlot(0f, 0f))
    }
}
