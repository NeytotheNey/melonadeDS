package me.magnum.melonds.impl.emulator

import android.net.FakeUri
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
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

    // RetroAchievements are off for GBA, so hardcore never starts and scripts stay allowed
    @Test
    fun aGbaSessionAllowsScripts() {
        val session = EmulatorSession()
        session.startSession(areRetroAchievementsEnabled = true, isRetroAchievementsHardcoreModeEnabled = true, sessionType = romSession(RomSystem.GBA))

        assertTrue(session.areLuaScriptsAllowed())
    }

    @Test
    fun aDsSessionInHardcoreBlocksScripts() {
        val session = EmulatorSession()
        session.startSession(areRetroAchievementsEnabled = true, isRetroAchievementsHardcoreModeEnabled = true, sessionType = romSession(RomSystem.DS))

        assertFalse(session.areLuaScriptsAllowed())
    }

    @Test
    fun aDsSessionWithoutHardcoreAllowsScripts() {
        val session = EmulatorSession()
        session.startSession(areRetroAchievementsEnabled = true, isRetroAchievementsHardcoreModeEnabled = false, sessionType = romSession(RomSystem.DS))

        assertTrue(session.areLuaScriptsAllowed())
    }
}
