package me.magnum.melonds.ui.common.crest

import android.net.FakeUri
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import org.junit.Assert.assertEquals
import org.junit.Test

class CrestSeedTest {

    private fun rom(hash: String, fileName: String) = Rom(
        name = "Game",
        developerName = "",
        fileName = fileName,
        uri = FakeUri("content://game"),
        parentTreeUri = null,
        config = RomConfig(),
        isDsiWareTitle = false,
        retroAchievementsHash = hash,
    )

    @Test
    fun theHashIsTheSeedElseTheFileNameElseTheName() {
        assertEquals("abc", crestSeed(rom("abc", "game.gba")))
        assertEquals("game.gba", crestSeed(rom("", "game.gba")))
        assertEquals("Game", crestSeed(rom("", "")))
    }
}
