package me.magnum.melonds.ui.romlist

import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LibraryKeysTest {

    private val actions = mutableListOf<LibraryKeyAction>()
    private val keys = LibraryKeys().apply { onAction = { actions += it } }

    @Test
    fun onlyTheNewPressActsButTheWholePressIsTaken() {
        assertTrue(keys.handle(KeyEvent.KEYCODE_BUTTON_Y, isDown = true, repeatCount = 0))
        assertTrue(keys.handle(KeyEvent.KEYCODE_BUTTON_Y, isDown = true, repeatCount = 1))
        assertTrue(keys.handle(KeyEvent.KEYCODE_BUTTON_Y, isDown = false, repeatCount = 0))

        assertEquals(listOf(LibraryKeyAction.SORT_FILTER), actions)
    }

    @Test
    fun aPressHeldSinceAnotherScreenDoesNothing() {
        keys.handle(KeyEvent.KEYCODE_BUTTON_START, isDown = true, repeatCount = 7)
        keys.handle(KeyEvent.KEYCODE_BUTTON_START, isDown = false, repeatCount = 0)

        assertEquals(emptyList<LibraryKeyAction>(), actions)
    }

    @Test
    fun startAndMenuBothOpenMore() {
        assertEquals(LibraryKeyAction.MORE, libraryKeyAction(KeyEvent.KEYCODE_BUTTON_START))
        assertEquals(LibraryKeyAction.MORE, libraryKeyAction(KeyEvent.KEYCODE_MENU))
    }

    @Test
    fun selectOpensTheDetails() {
        assertEquals(LibraryKeyAction.DETAILS, libraryKeyAction(KeyEvent.KEYCODE_BUTTON_SELECT))
    }

    @Test
    fun confirmBackAndDpadKeepTheirUsualMeaning() {
        listOf(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_X).forEach {
            assertFalse(keys.handle(it, isDown = true, repeatCount = 0))
        }
    }

    @Test
    fun withoutALibraryOnScreenNothingIsTaken() {
        keys.onAction = null

        assertFalse(keys.handle(KeyEvent.KEYCODE_BUTTON_X, isDown = true, repeatCount = 0))
    }

    @Test
    fun aHeldDirectionCountsAllAlongAndAnyOtherHeldKeyOnce() {
        listOf(KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT).forEach {
            assertTrue(isLibraryPress(it, repeatCount = 0))
            assertTrue(isLibraryPress(it, repeatCount = 5))
        }
        listOf(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_BUTTON_L1).forEach {
            assertTrue(isLibraryPress(it, repeatCount = 0))
            assertFalse(isLibraryPress(it, repeatCount = 1))
        }
    }

    @Test
    fun systemKeysAreNotThePlayersDoing() {
        listOf(KeyEvent.KEYCODE_VOLUME_UP, KeyEvent.KEYCODE_VOLUME_DOWN, KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE, KeyEvent.KEYCODE_BRIGHTNESS_UP, KeyEvent.KEYCODE_POWER, KeyEvent.KEYCODE_HOME).forEach {
            assertFalse(isLibraryPress(it, repeatCount = 0))
        }
    }

    @Test
    fun aPressIsReportedBeforeItActs() {
        val events = mutableListOf<String>()
        keys.onPress = { events += "press" }
        keys.onAction = { events += it.name }

        keys.handle(KeyEvent.KEYCODE_VOLUME_UP, isDown = true, repeatCount = 0)
        keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 0)
        keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = false, repeatCount = 0)
        keys.handle(KeyEvent.KEYCODE_BUTTON_X, isDown = true, repeatCount = 0)

        assertEquals(listOf("press", "press", "SEARCH"), events)
    }
}
