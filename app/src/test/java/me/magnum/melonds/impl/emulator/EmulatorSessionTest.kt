package me.magnum.melonds.impl.emulator

import android.net.FakeUri
import me.magnum.melonds.domain.model.emulator.EmulatorSessionUpdateAction
import me.magnum.melonds.domain.model.retroachievements.GameAchievementData
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class EmulatorSessionTest {

    private fun romSession(system: RomSystem): EmulatorSession.SessionType {
        val rom = Rom(
            name = "Game",
            developerName = "",
            fileName = "game",
            uri = FakeUri("content://game"),
            parentTreeUri = null,
            config = RomConfig(),
            isDsiWareTitle = false,
            retroAchievementsHash = "",
            system = system,
        )
        return EmulatorSession.SessionType.RomSession(rom)
    }

    private fun session(system: RomSystem, isLoggedIn: Boolean, isHardcoreOn: Boolean): EmulatorSession {
        return EmulatorSession().apply {
            startSession(isLoggedIn, isHardcoreOn, romSession(system))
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

    // As on the DS: scripts run without hardcore, and hardcore turns them off
    @Test
    fun aGbaSessionRunsLuaWithoutHardcoreAndBlocksItInHardcore() {
        assertTrue(session(RomSystem.GBA, isLoggedIn = true, isHardcoreOn = false).areLuaScriptsAllowed())
        assertTrue(session(RomSystem.GBA, isLoggedIn = false, isHardcoreOn = true).areLuaScriptsAllowed())
        assertFalse(session(RomSystem.GBA, isLoggedIn = true, isHardcoreOn = true).areLuaScriptsAllowed())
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
