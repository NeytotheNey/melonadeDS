package me.magnum.melonds.ui.common

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class KeyClickDetectorTest {

    private val detector = KeyClickDetector()

    @Test
    fun onlyTheReleaseOfAPressIsAClick() {
        assertFalse(press())
        assertFalse(press(repeatCount = 1))
        assertTrue(release())
        assertFalse(release())
    }

    @Test
    fun aPressThatBeganOnThePreviousScreenIsNotAClick() {
        assertFalse(release())

        assertFalse(press(repeatCount = 5))
        assertFalse(release())
    }

    @Test
    fun aCanceledPressIsNotAClick() {
        press()
        assertFalse(release(isCanceled = true))
        assertFalse(release())
    }

    private fun press(repeatCount: Int = 0) = detector.onKey(isDown = true, repeatCount = repeatCount, isCanceled = false)

    private fun release(isCanceled: Boolean = false) = detector.onKey(isDown = false, repeatCount = 0, isCanceled = isCanceled)
}
