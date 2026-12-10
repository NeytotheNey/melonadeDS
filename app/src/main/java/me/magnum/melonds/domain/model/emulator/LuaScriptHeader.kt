package me.magnum.melonds.domain.model.emulator

/** What a script says about itself in its leading comment block; the header grammar is in MODS.md. */
data class LuaScriptHeader(
    val description: String?,
    val options: List<LuaScriptOption>,
    val unreadableOptionCount: Int,
)
