package me.magnum.melonds.ui.romdetails

import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RomDetailsKeysTest {

    private var tab = 1
    private var launches = 0
    private val keys = RomDetailsKeys().apply {
        onLaunch = { launches++ }
        onStepTab = { step -> (tab + step in 0..2).also { if (it) tab += step } }
    }

    @Test
    fun shoulderButtonsStepThroughTheTabsFromTheFirstPress() {
        assertTrue(down(KeyEvent.KEYCODE_BUTTON_L1))
        assertFalse(up(KeyEvent.KEYCODE_BUTTON_L1))
        assertEquals(0, tab)

        assertTrue(down(KeyEvent.KEYCODE_BUTTON_R1))
        assertFalse(up(KeyEvent.KEYCODE_BUTTON_R1))
        assertEquals(1, tab)
    }

    @Test
    fun aStepPastTheFirstOrLastTabIsNotTaken() {
        tab = 0
        assertFalse(down(KeyEvent.KEYCODE_BUTTON_L1))
        assertEquals(0, tab)

        tab = 2
        assertFalse(down(KeyEvent.KEYCODE_BUTTON_R1))
        assertEquals(2, tab)
    }

    @Test
    fun startLaunchesOnTheRelease() {
        assertTrue(down(KeyEvent.KEYCODE_BUTTON_START))
        assertTrue(down(KeyEvent.KEYCODE_BUTTON_START, repeatCount = 1))
        assertEquals(0, launches)

        assertTrue(up(KeyEvent.KEYCODE_BUTTON_START))
        assertEquals(1, launches)
    }

    @Test
    fun aCanceledStartDoesNotLaunch() {
        down(KeyEvent.KEYCODE_BUTTON_START)
        up(KeyEvent.KEYCODE_BUTTON_START, isCanceled = true)

        assertEquals(0, launches)
    }

    @Test
    fun aPressHeldSinceAnotherScreenDoesNothing() {
        listOf(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_R1).forEach {
            assertTrue(down(it, repeatCount = 7))
            assertTrue(up(it))
        }

        assertEquals(1, tab)
        assertEquals(0, launches)
    }

    @Test
    fun aPressHeldSinceAnotherScreenIsTakenBeforeTheScreenIsUp() {
        keys.onLaunch = null
        keys.onStepTab = null

        assertTrue(down(KeyEvent.KEYCODE_BUTTON_A, repeatCount = 7))
        assertTrue(up(KeyEvent.KEYCODE_BUTTON_A))
        assertFalse(down(KeyEvent.KEYCODE_BUTTON_R1))
    }

    @Test
    fun otherKeysKeepTheirUsualMeaning() {
        listOf(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_L).forEach {
            assertFalse(down(it))
            assertFalse(up(it))
        }
    }

    private fun down(keyCode: Int, repeatCount: Int = 0) = keys.handle(keyCode, isDown = true, repeatCount, isCanceled = false)

    private fun up(keyCode: Int, isCanceled: Boolean = false) = keys.handle(keyCode, isDown = false, repeatCount = 0, isCanceled)
}
