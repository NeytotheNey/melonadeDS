package me.magnum.melonds.ui.common.pixel

import org.junit.Assert.assertEquals
import org.junit.Test

class PixelCartridgeTest {

    @Test
    fun theDsCardHasAChamferedTopRightCornerAndCutOtherCorners() {
        val ds = CartridgeShape.DS
        assertEquals(CartridgePart.NONE, cartridgePart(ds, 0, 0))
        assertEquals(CartridgePart.OUTLINE, cartridgePart(ds, 1, 0))
        assertEquals(CartridgePart.NONE, cartridgePart(ds, ds.columns - 1, 6))
        assertEquals(CartridgePart.OUTLINE, cartridgePart(ds, ds.columns - 1, 7))
        assertEquals(CartridgePart.NONE, cartridgePart(ds, 0, ds.rows - 1))
    }

    @Test
    fun theGbaCartridgeHasRoundedCornersAndANotchAtTheTopCenter() {
        val gba = CartridgeShape.GBA
        assertEquals(CartridgePart.NONE, cartridgePart(gba, 1, 0))
        assertEquals(CartridgePart.OUTLINE, cartridgePart(gba, 2, 0))
        assertEquals(CartridgePart.NONE, cartridgePart(gba, 32, 2))
        assertEquals(CartridgePart.OUTLINE, cartridgePart(gba, 32, 3))
    }

    @Test
    fun theFaceIsShadedLitTopLeftAndDarkBottomRight() {
        val ds = CartridgeShape.DS
        assertEquals(CartridgePart.HIGHLIGHT, cartridgePart(ds, 1, 20))
        assertEquals(CartridgePart.SHADOW, cartridgePart(ds, ds.columns - 2, 20))
        assertEquals(CartridgePart.SHADOW, cartridgePart(ds, 20, ds.rows - 2))
        assertEquals(CartridgePart.BASE, cartridgePart(ds, 3, 20))
    }

    @Test
    fun theLabelHasAnOutlineAndAClearInside() {
        val gba = CartridgeShape.GBA
        assertEquals(CartridgePart.OUTLINE, cartridgePart(gba, gba.labelLeft, gba.labelTop + 5))
        assertEquals(CartridgePart.LABEL, cartridgePart(gba, gba.labelLeft + 1, gba.labelTop + 1))
        assertEquals(CartridgePart.OUTLINE, cartridgePart(gba, gba.labelLeft + gba.labelColumns - 1, gba.labelTop + gba.labelRows - 1))
    }

    @Test
    fun gripLinesSitAtTheTop() {
        assertEquals(CartridgePart.GRIP, cartridgePart(CartridgeShape.DS, 9, 3))
        assertEquals(CartridgePart.BASE, cartridgePart(CartridgeShape.DS, 10, 3))
        assertEquals(CartridgePart.GRIP, cartridgePart(CartridgeShape.GBA, 9, 5))
        assertEquals(CartridgePart.BASE, cartridgePart(CartridgeShape.GBA, 9, 6))
        assertEquals(CartridgePart.BASE, cartridgePart(CartridgeShape.GBA, 30, 5))
    }

    @Test
    fun theWidestCartridgeFitsTheColumnInWholePixels() {
        assertEquals(5, cartridgeScale(349))
        assertEquals(2, cartridgeScale(132))
        assertEquals(1, cartridgeScale(40))
    }
}
