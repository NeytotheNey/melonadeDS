package me.magnum.melonds.domain.model.emulator

import me.magnum.melonds.domain.model.Cheat

/** What a launch reads for the ROM beside its load: the header's [gameCode], null if it couldn't be read, and the [cheats] that are on. */
class RomLaunchInfo(val gameCode: String?, val cheats: List<Cheat>)
