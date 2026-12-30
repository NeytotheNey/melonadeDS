package me.magnum.melonds.ui.romlist

import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LibraryKeysTest {

    private val actions = mutableListOf<LibraryKeyAction>()
    private val keys = LibraryKeys().apply { onAction = { actions += it } }

    private var isConfirmActive = true
    private var hasFocusedGame = false
    private val confirms = mutableListOf<String>()
    private val confirmKeys = LibraryKeys(holdMs = { 400 }).apply {
        confirm = ShownGameConfirm({ isConfirmActive }, { hasFocusedGame }) { isHeld -> confirms += if (isHeld) "settings" else "play" }
    }

    private fun confirmDown(repeatCount: Int = 0, time: Long = 0): Boolean {
        return confirmKeys.handle(KeyEvent.KEYCODE_BUTTON_A, isDown = true, repeatCount, eventTime = time)
    }

    private fun confirmUp(time: Long = 100, isCanceled: Boolean = false): Boolean {
        return confirmKeys.handle(KeyEvent.KEYCODE_BUTTON_A, isDown = false, repeatCount = 0, isCanceled = isCanceled, eventTime = time)
    }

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

    @Test
    fun onlyTheDpadIsADirection() {
        val directions = mutableListOf<Boolean>()
        keys.onPress = { directions += it }

        listOf(KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_TAB, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_BUTTON_L1).forEach {
            keys.handle(it, isDown = true, repeatCount = 0)
        }

        assertEquals(listOf(true, false, false, false), directions)
    }

    @Test
    fun theDirectionThatEndsTouchModeOnTheShownGameMovesOnFromIt() {
        val presses = mutableListOf<Boolean>()
        keys.onPress = { presses += it }
        keys.touchEnd = TouchEnd.ON_SHOWN_GAME

        assertFalse(keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 0))
        assertEquals(listOf(true), presses)
    }

    @Test
    fun anyOtherKeyThatEndsTouchModeOnTheShownGameDoesNoMore() {
        keys.onPress = { throw AssertionError("Counts as a press") }
        keys.touchEnd = TouchEnd.ON_SHOWN_GAME

        listOf(KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_SPACE, KeyEvent.KEYCODE_TAB).forEach {
            assertTrue(keys.handle(it, isDown = true, repeatCount = 0))
        }
    }

    @Test
    fun noKeyMovesOnFromAShownGameThatIsStillToTakeTheFocus() {
        keys.touchEnd = TouchEnd.TO_SHOWN_GAME
        assertTrue(keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 0))

        // The next press, or the same one held
        keys.touchEnd = TouchEnd.AS_USUAL
        assertFalse(keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 1))
    }

    @Test
    fun confirmWithoutAFocusPlaysOnceAndOnTheRelease() {
        assertTrue(confirmDown())
        assertEquals(emptyList<String>(), confirms)

        assertTrue(confirmUp())
        assertEquals(listOf("play"), confirms)
    }

    @Test
    fun aHeldConfirmOpensTheSettingsOnceAndItsReleaseDoesNothing() {
        confirmDown()
        assertTrue(confirmDown(repeatCount = 1, time = 399))
        assertEquals(emptyList<String>(), confirms)

        assertTrue(confirmDown(repeatCount = 2, time = 400))
        assertTrue(confirmDown(repeatCount = 3, time = 450))
        assertTrue(confirmUp(time = 500))
        assertEquals(listOf("settings"), confirms)
    }

    @Test
    fun aLateReleaseIsAHoldToo() {
        confirmDown(time = 1000)
        confirmUp(time = 1400)

        assertEquals(listOf("settings"), confirms)
    }

    @Test
    fun repeatsThatStartEarlyDoNotMakeAPressAHold() {
        confirmDown()
        confirmDown(repeatCount = 1, time = 150)
        confirmDown(repeatCount = 2, time = 200)
        confirmUp(time = 220)

        assertEquals(listOf("play"), confirms)
    }

    @Test
    fun aCanceledConfirmDoesNothing() {
        confirmDown()
        assertTrue(confirmUp(isCanceled = true))

        assertEquals(emptyList<String>(), confirms)
    }

    @Test
    fun confirmGoesToTheFocusWhileThereIsOne() {
        isConfirmActive = false

        assertFalse(confirmDown())
        assertFalse(confirmDown(repeatCount = 1, time = 500))
        assertFalse(confirmUp(time = 600))
        assertEquals(emptyList<String>(), confirms)
    }

    @Test
    fun aConfirmThatBeganElsewhereNeverPlaysWhenATouchComesInBetween() {
        isConfirmActive = false
        assertFalse(confirmDown())
        isConfirmActive = true

        // Taken, or it would bring the focus to a game and press that
        assertTrue(confirmDown(repeatCount = 1, time = 500))
        assertTrue(confirmUp(time = 600))
        assertEquals(emptyList<String>(), confirms)

        confirmDown(time = 1000)
        confirmUp(time = 1100)
        assertEquals(listOf("play"), confirms)
    }

    @Test
    fun aConfirmThatBeganOnAGameStaysWithItWhenATouchComesInBetween() {
        isConfirmActive = false
        hasFocusedGame = true
        confirmDown()
        isConfirmActive = true

        assertFalse(confirmDown(repeatCount = 1, time = 500))
        assertFalse(confirmUp(time = 600))
        assertEquals(emptyList<String>(), confirms)
    }

    @Test
    fun aConfirmThatLosesTheShownGameDoesNothingButIsStillTaken() {
        confirmDown()
        isConfirmActive = false
        assertTrue(confirmDown(repeatCount = 1, time = 400))
        isConfirmActive = true

        assertTrue(confirmDown(repeatCount = 2, time = 450))
        assertTrue(confirmUp(time = 500))
        assertEquals(emptyList<String>(), confirms)
    }

    @Test
    fun aConfirmHeldSinceAnotherScreenIsTakenAndDoesNothing() {
        listOf(true, false).forEach {
            isConfirmActive = it
            assertTrue(confirmDown(repeatCount = 7, time = 900))
            assertTrue(confirmUp(time = 950))
        }

        assertEquals(emptyList<String>(), confirms)
    }

    @Test
    fun otherConfirmKeysAreLeftToAndroid() {
        listOf(KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_SPACE).forEach {
            assertFalse(confirmKeys.handle(it, isDown = true, repeatCount = 0))
            assertFalse(confirmKeys.handle(it, isDown = false, repeatCount = 0))
        }

        assertEquals(emptyList<String>(), confirms)
    }

    @Test
    fun aDirectionIsHeldOnceItRepeatsAndNotWhenItIsTapped() {
        repeat(5) {
            keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 0)
            assertFalse(keys.isDirectionHeld)
            keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = false, repeatCount = 0)
        }
        // Let go a bit late
        keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 1)
        assertFalse(keys.isDirectionHeld)

        keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 2)
        assertTrue(keys.isDirectionHeld)
        keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = false, repeatCount = 0)
        assertFalse(keys.isDirectionHeld)
    }

    @Test
    fun anotherKeyEndsAHeldDirection() {
        keys.handle(KeyEvent.KEYCODE_DPAD_DOWN, isDown = true, repeatCount = 5)
        keys.handle(KeyEvent.KEYCODE_BUTTON_R1, isDown = true, repeatCount = 0)
        assertFalse(keys.isDirectionHeld)
    }
}
