package me.magnum.melonds.impl.emulator

import me.magnum.melonds.domain.model.emulator.EmulatorSessionUpdateAction
import me.magnum.melonds.domain.model.retroachievements.GameAchievementData
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class EmulatorSessionTest {

    // The unit tests' android.jar has no Uri to build a Rom with, so the Rom is made without its constructor and only its system is set
    private fun romOf(system: RomSystem): Rom {
        val unsafeClass = Class.forName("sun.misc.Unsafe")
        val unsafe = unsafeClass.getDeclaredField("theUnsafe").apply { isAccessible = true }.get(null)
        val rom = unsafeClass.getMethod("allocateInstance", Class::class.java).invoke(unsafe, Rom::class.java) as Rom
        Rom::class.java.getDeclaredField("system").apply { isAccessible = true }.set(rom, system)
        return rom
    }

    private fun session(system: RomSystem, isLoggedIn: Boolean, isHardcoreOn: Boolean): EmulatorSession {
        return EmulatorSession().apply {
            startSession(isLoggedIn, isHardcoreOn, EmulatorSession.SessionType.RomSession(romOf(system)))
        }
    }

    @Test
    fun aGbaSessionInHardcoreBlocksStateLoadsRewindAndCheats() {
        val session = session(RomSystem.GBA, isLoggedIn = true, isHardcoreOn = true)

        assertTrue(session.isRetroAchievementsHardcoreModeEnabled)
        assertFalse(session.areSaveStateLoadsAllowed())
        assertFalse(session.areCheatsEnabled())
        assertTrue(session.areLeaderboardsEnabled())
    }

    @Test
    fun aGbaSessionWithHardcoreOffAllowsStateLoadsRewindAndCheats() {
        val session = session(RomSystem.GBA, isLoggedIn = true, isHardcoreOn = false)

        assertTrue(session.areSaveStateLoadsAllowed())
        assertTrue(session.areCheatsEnabled())
    }

    @Test
    fun aGbaSessionWithoutALoginHasNoHardcore() {
        val session = session(RomSystem.GBA, isLoggedIn = false, isHardcoreOn = true)

        assertFalse(session.isRetroAchievementsHardcoreModeEnabled)
        assertTrue(session.areSaveStateLoadsAllowed())
        assertTrue(session.areCheatsEnabled())
    }

    @Test
    fun aGbaSessionNeverRunsLua() {
        assertFalse(session(RomSystem.GBA, isLoggedIn = true, isHardcoreOn = false).areLuaScriptsAllowed())
        assertFalse(session(RomSystem.GBA, isLoggedIn = false, isHardcoreOn = false).areLuaScriptsAllowed())
    }

    @Test
    fun aGbaSessionWithALoadedSetHasRetroAchievements() {
        val session = session(RomSystem.GBA, isLoggedIn = true, isHardcoreOn = false)

        session.updateRetroAchievementsIntegrationStatus(GameAchievementData.IntegrationStatus.ENABLED_FULL)

        assertTrue(session.areRetroAchievementsEnabled())
    }

    @Test
    fun aLoginDuringAGbaSessionTurnsRetroAchievementsOn() {
        val session = session(RomSystem.GBA, isLoggedIn = false, isHardcoreOn = false)

        val actions = session.updateRetroAchievementsSettings(areRetroAchievementsAvailable = true, isHardcoreModeEnabled = false)

        assertEquals(listOf(EmulatorSessionUpdateAction.EnableRetroAchievements), actions)
    }

    @Test
    fun aDsSessionKeepsItsResults() {
        val hardcore = session(RomSystem.DS, isLoggedIn = true, isHardcoreOn = true)
        assertTrue(hardcore.isRetroAchievementsHardcoreModeEnabled)
        assertFalse(hardcore.areSaveStateLoadsAllowed())
        assertFalse(hardcore.areCheatsEnabled())
        assertFalse(hardcore.areLuaScriptsAllowed())

        val softcore = session(RomSystem.DS, isLoggedIn = true, isHardcoreOn = false)
        assertTrue(softcore.areSaveStateLoadsAllowed())
        assertTrue(softcore.areCheatsEnabled())
        assertTrue(softcore.areLuaScriptsAllowed())

        val loggedOut = session(RomSystem.DS, isLoggedIn = false, isHardcoreOn = true)
        assertFalse(loggedOut.isRetroAchievementsHardcoreModeEnabled)
        assertTrue(loggedOut.areSaveStateLoadsAllowed())
        assertTrue(loggedOut.areLuaScriptsAllowed())
    }
}
