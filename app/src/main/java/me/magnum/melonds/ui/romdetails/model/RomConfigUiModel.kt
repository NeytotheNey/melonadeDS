package me.magnum.melonds.ui.romdetails.model

import me.magnum.melonds.domain.model.rom.config.RomModsConfig
import me.magnum.melonds.domain.model.rom.config.RuntimeConsoleType
import me.magnum.melonds.domain.model.rom.config.RuntimeMicSource
import java.util.UUID

data class RomConfigUiModel(
    val runtimeConsoleType: RuntimeConsoleType = RuntimeConsoleType.DEFAULT,
    val doubleArm9Clock: Boolean = false,
    val runtimeMicSource: RuntimeMicSource = RuntimeMicSource.DEFAULT,
    val layoutId: UUID? = null,
    val layoutName: String? = null,
    val controllerProfileId: UUID? = null,
    // Null for the default mapping, also when the game's profile doesn't exist any more
    val controllerProfileName: String? = null,
    val gbaSlotConfig: RomGbaSlotConfigUiModel = RomGbaSlotConfigUiModel(),
    val customName: String? = null,
    val mods: RomModsConfig = RomModsConfig(),
    val luaScripts: RomLuaScriptsUiModel = RomLuaScriptsUiModel(),
)
