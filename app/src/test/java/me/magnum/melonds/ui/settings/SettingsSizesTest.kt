package me.magnum.melonds.ui.settings

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SettingsSizesTest {
    @Test
    fun theMockupsWindowHasMenuPageAndPreview() {
        val sizes = SettingsSizes(1280, 720)

        assertTrue(sizes.isTwoSides)
        assertFalse(sizes.isCompact)
        assertEquals(270, sizes.menuWidth)
        assertTrue(sizes.hasPreviewColumn)
        assertFalse(sizes.hasPreviewCard)
    }

    @Test
    fun thePreviewLeavesThePageItsWidth() {
        // The page is what the margins, the menu, two gaps and the preview leave
        assertEquals(560, 1202 - 40 - 270 - 32 - 300)
        assertTrue(SettingsSizes(1202, 720).hasPreviewColumn)
        assertFalse(SettingsSizes(1201, 720).hasPreviewColumn)
    }

    @Test
    fun theDuosLowerScreenHasTwoSidesWithANarrowMenu() {
        val sizes = SettingsSizes(640, 480)

        assertTrue(sizes.isTwoSides)
        assertTrue(sizes.isCompact)
        assertEquals(230, sizes.menuWidth)
        assertFalse(sizes.hasPreviewColumn)
        assertFalse(sizes.hasPreviewCard)
    }

    @Test
    fun theDuosUpperScreenHasTheFullMenuAndASmallHeader() {
        val sizes = SettingsSizes(833, 468)

        assertTrue(sizes.isTwoSides)
        assertTrue(sizes.isCompact)
        assertEquals(270, sizes.menuWidth)
        assertFalse(sizes.hasPreviewColumn)
    }

    @Test
    fun aPhoneInPortraitHasThePreviewOverThePage() {
        val sizes = SettingsSizes(412, 915)

        assertFalse(sizes.isTwoSides)
        assertTrue(sizes.hasPreviewCard)
        assertTrue(sizes.hasResumeInCard)
        assertFalse(sizes.hasPreviewColumn)
    }

    @Test
    fun aLowNarrowWindowKeepsItsHeightForThePage() {
        assertFalse(SettingsSizes(412, 700).hasResumeInCard)
        assertFalse(SettingsSizes(412, 500).hasPreviewCard)
    }

    @Test
    fun thePreviewsLettersAreTheInitialsOfItsGame() {
        assertEquals("YG", initials("Your game"))
        assertEquals("A", initials(" a "))
        assertEquals("", initials(""))
    }
}
