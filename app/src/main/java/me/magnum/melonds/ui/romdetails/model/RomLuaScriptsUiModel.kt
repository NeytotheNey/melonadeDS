package me.magnum.melonds.ui.romdetails.model

import me.magnum.melonds.domain.model.emulator.LuaLayoutChoice
import me.magnum.melonds.domain.model.emulator.LuaScriptHeader

/** What the Mods tab's scripts section needs besides the scripts in the ROM config; see each field. */
data class RomLuaScriptsUiModel(
    val folderPath: String? = null,
    val isFolderMissing: Boolean = false,
    val isFolderEmpty: Boolean = false,
    val areScriptsBlockedByHardcore: Boolean = false,
    val headers: Map<String, LuaScriptHeader> = emptyMap(),
    val dataSizes: Map<String, Long> = emptyMap(),
    val layouts: List<LuaLayoutChoice>? = null,
)
