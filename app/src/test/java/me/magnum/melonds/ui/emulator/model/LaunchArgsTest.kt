package me.magnum.melonds.ui.emulator.model

import android.net.FakeUri
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.impl.roms.MovedRomUris
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LaunchArgsTest {

    private val movedRomUris = MovedRomUris().apply { move("old/a.nds", "new/a.nds") }

    private fun rom(uri: String) = Rom(
        name = "Game",
        developerName = "Dev",
        fileName = uri.substringAfterLast('/'),
        uri = FakeUri(uri),
        parentTreeUri = null,
        config = RomConfig(),
        isDsiWareTitle = false,
        retroAchievementsHash = "abc",
    )

    private fun LaunchArgs.matches(state: EmulatorState) = matchesRunningState(state, movedRomUris::isSameRom)

    @Test
    fun aGameThatAFolderChangeMovedIsStillTheRunningOne() {
        val running = EmulatorState.RunningRom(rom("old/a.nds"), gbaCompanionId = 0)

        assertTrue(LaunchArgs.RomObject(rom("new/a.nds")).matches(running))
        assertTrue(LaunchArgs.RomUri(FakeUri("new/a.nds")).matches(running))
    }

    @Test
    fun anotherGameIsNotTheRunningOne() {
        val running = EmulatorState.RunningRom(rom("old/a.nds"), gbaCompanionId = 0)

        assertFalse(LaunchArgs.RomObject(rom("new/b.nds")).matches(running))
        assertFalse(LaunchArgs.RomUri(FakeUri("new/b.nds")).matches(running))
        assertFalse(LaunchArgs.RomObject(rom("old/a.nds")).matches(EmulatorState.RunningFirmware(ConsoleType.DS)))
    }
}
