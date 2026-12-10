package me.magnum.melonds.domain.model.emulator

/** A script sent to the emulator at launch; read by native code, so fields can't be renamed. */
class LuaScriptSetup(
    val name: String,
    // Bytes, since modified UTF-8 can't carry everything a Lua file may contain
    val source: ByteArray,
    val savedData: ByteArray?,
    val dataGameKey: String,
    val options: Array<LuaScriptOptionValue>,
)
