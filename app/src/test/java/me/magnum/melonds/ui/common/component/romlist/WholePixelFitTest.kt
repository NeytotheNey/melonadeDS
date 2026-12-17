package me.magnum.melonds.ui.common.component.romlist

import androidx.compose.ui.unit.IntSize
import org.junit.Assert.assertEquals
import org.junit.Test

class WholePixelFitTest {

    private val icon = IntSize(32, 32)

    @Test
    fun anIconGrowsByWholePixelsOnly() {
        assertEquals(IntSize(64, 64), wholePixelFit(IntSize(95, 80), icon))
        assertEquals(IntSize(96, 96), wholePixelFit(IntSize(200, 96), icon))
        assertEquals(icon, wholePixelFit(IntSize(32, 40), icon))
    }

    @Test
    fun aBoxSmallerThanTheIconShrinksItInItsOwnShape() {
        assertEquals(IntSize(24, 24), wholePixelFit(IntSize(24, 30), icon))
        assertEquals(IntSize(20, 10), wholePixelFit(IntSize(20, 20), IntSize(40, 20)))
    }

    @Test
    fun anEmptyPictureTakesNoSpace() {
        assertEquals(IntSize.Zero, wholePixelFit(IntSize(50, 50), IntSize(0, 32)))
    }
}
