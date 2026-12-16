package me.magnum.melonds.ui.romlist

import android.content.Intent
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class EndedGameTest {

    @Test
    fun theStartAfterAGameMayNameIt() {
        assertTrue(mayNameEndedGame(isRestored = false, Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    @Test
    fun aRebuiltLibraryHasTakenItAlready() {
        assertFalse(mayNameEndedGame(isRestored = true, Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    @Test
    fun recentsSendsTheOldIntentAgain() {
        assertFalse(mayNameEndedGame(isRestored = false, Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY))
    }
}
