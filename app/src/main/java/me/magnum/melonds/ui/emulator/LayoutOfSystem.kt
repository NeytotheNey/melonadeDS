package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.onCompletion
import kotlinx.coroutines.flow.takeWhile
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.RomSystem

/** Ends at a layout of another system as at a missing one, so the fallback after it applies and nothing waits on it. */
fun Flow<LayoutConfiguration>.whileOfSystem(system: RomSystem): Flow<LayoutConfiguration> {
    return takeWhile { it.system == system }
}

/** The player's layout: the wide one while it exists, else the newest of [romLayouts] while it exists, else the global one. */
@OptIn(ExperimentalCoroutinesApi::class)
fun getPlayerLayout(
    wideLayout: Flow<LayoutConfiguration>?,
    romLayouts: Flow<Flow<LayoutConfiguration>?>,
    globalLayout: Flow<LayoutConfiguration>,
): Flow<LayoutConfiguration> {
    val normalLayout = romLayouts.flatMapLatest { it?.followedBy(globalLayout) ?: globalLayout }
    return wideLayout?.followedBy(normalLayout) ?: normalLayout
}

private fun Flow<LayoutConfiguration>.followedBy(next: Flow<LayoutConfiguration>): Flow<LayoutConfiguration> {
    return onCompletion { cause ->
        if (cause == null) {
            emitAll(next)
        }
    }
}
