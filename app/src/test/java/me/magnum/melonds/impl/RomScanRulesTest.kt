package me.magnum.melonds.impl

import android.net.FakeUri
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.model.rom.config.RuntimeConsoleType
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.util.Date
import kotlin.time.Duration.Companion.minutes

class RomScanRulesTest {

    private val uri = FakeUri("content://tree/roms/document/game.nds")

    private fun scannedRom(name: String = "Game", hash: String = "abc", system: RomSystem = RomSystem.DS) = Rom(
        name = name,
        developerName = "Dev",
        fileName = "game.nds",
        uri = uri,
        parentTreeUri = null,
        config = RomConfig(),
        lastPlayed = null,
        isDsiWareTitle = false,
        retroAchievementsHash = hash,
        system = system,
    )

    private val playedRom = scannedRom().copy(
        config = RomConfig(runtimeConsoleType = RuntimeConsoleType.DSi),
        lastPlayed = Date(1_000),
        totalPlayTime = 5.minutes,
    )

    @Test
    fun aPlayedRomWithTheSameScannedFieldsIsNotChanged() {
        assertNull(mergeScannedRom(playedRom, scannedRom()))
    }

    @Test
    fun aChangedScannedFieldIsTakenAndTheUserDataStays() {
        val merged = mergeScannedRom(playedRom, scannedRom(name = "New name", hash = "def", system = RomSystem.GBA))!!

        assertEquals("New name", merged.name)
        assertEquals("def", merged.retroAchievementsHash)
        assertEquals(RomSystem.GBA, merged.system)
        assertEquals(playedRom.config, merged.config)
        assertEquals(playedRom.lastPlayed, merged.lastPlayed)
        assertEquals(playedRom.totalPlayTime, merged.totalPlayTime)
    }
}
