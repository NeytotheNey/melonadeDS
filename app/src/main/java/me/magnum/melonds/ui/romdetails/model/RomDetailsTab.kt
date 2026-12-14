package me.magnum.melonds.ui.romdetails.model

import me.magnum.melonds.domain.model.rom.RomSystem

enum class RomDetailsTab {
    CONFIG,
    MODS,
    RETRO_ACHIEVEMENTS,
}

/** The tabs ROM details shows for a ROM of [system], one pager page each in this order; the GBA core runs no mods. */
fun romDetailsTabs(system: RomSystem): List<RomDetailsTab> {
    return when (system) {
        RomSystem.DS -> RomDetailsTab.entries
        RomSystem.GBA -> listOf(RomDetailsTab.CONFIG, RomDetailsTab.RETRO_ACHIEVEMENTS)
    }
}
