package me.magnum.melonds.domain.model.rom.config

import org.junit.Assert.assertEquals
import org.junit.Test
import java.util.UUID

class RomConfigLiveSettingsTest {

    private val launched = RomConfig(
        runtimeConsoleType = RuntimeConsoleType.DS,
        runtimeMicSource = RuntimeMicSource.BLOW,
        layoutId = UUID.randomUUID(),
        gbaSlotConfig = RomGbaSlotConfig.RumblePak,
        customName = "Launched",
        mods = RomModsConfig(wideCamera = false, luaScripts = listOf(RomLuaScript("a.lua", enabled = true))),
        screensSwapped = false,
        doubleArm9Clock = false,
        controllerProfileId = UUID.randomUUID(),
    )

    private val edited = RomConfig(
        runtimeConsoleType = RuntimeConsoleType.DSi,
        runtimeMicSource = RuntimeMicSource.DEVICE,
        layoutId = UUID.randomUUID(),
        gbaSlotConfig = RomGbaSlotConfig.MotionPakRetail,
        customName = "Edited",
        mods = RomModsConfig(wideCamera = true, luaScripts = listOf(RomLuaScript("a.lua", enabled = false))),
        screensSwapped = true,
        doubleArm9Clock = true,
        controllerProfileId = UUID.randomUUID(),
    )

    @Test
    fun onlyTheLayoutTheKeyMappingAndTheMicrophoneSourceApplyDuringTheGame() {
        val expected = launched.copy(layoutId = edited.layoutId, controllerProfileId = edited.controllerProfileId, runtimeMicSource = edited.runtimeMicSource)

        assertEquals(expected, launched.withLiveSettingsOf(edited))
    }

    @Test
    fun goingBackToTheDefaultMappingAppliesDuringTheGame() {
        assertEquals(null, launched.withLiveSettingsOf(edited.copy(controllerProfileId = null)).controllerProfileId)
    }

    @Test
    fun goingBackToTheGlobalLayoutAppliesDuringTheGame() {
        assertEquals(null, launched.withLiveSettingsOf(edited.copy(layoutId = null)).layoutId)
    }
}
