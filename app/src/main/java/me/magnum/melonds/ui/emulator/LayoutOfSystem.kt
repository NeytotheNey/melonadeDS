package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.takeWhile
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.RomSystem

/** Ends at a layout of another system as at a missing one, so the fallback after it applies and nothing waits on it. */
fun Flow<LayoutConfiguration>.whileOfSystem(system: RomSystem): Flow<LayoutConfiguration> {
    return takeWhile { it.system == system }
}
