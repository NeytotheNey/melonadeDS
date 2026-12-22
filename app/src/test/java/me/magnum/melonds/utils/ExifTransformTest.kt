package me.magnum.melonds.utils

import org.junit.Assert.assertEquals
import org.junit.Test

class ExifTransformTest {
    @Test
    fun eachOrientationHasItsTurnAndMirroring() {
        val expected = mapOf(
            1 to ExifTransform(0, false),
            2 to ExifTransform(0, true),
            3 to ExifTransform(180, false),
            4 to ExifTransform(180, true),
            5 to ExifTransform(270, true),
            6 to ExifTransform(90, false),
            7 to ExifTransform(90, true),
            8 to ExifTransform(270, false),
        )

        assertEquals(expected, expected.keys.associateWith { ExifTransform.of(it) })
    }

    @Test
    fun missingOrUnknownOrientationChangesNothing() {
        assertEquals(ExifTransform.NONE, ExifTransform.of(0))
        assertEquals(ExifTransform.NONE, ExifTransform.of(9))
    }
}
