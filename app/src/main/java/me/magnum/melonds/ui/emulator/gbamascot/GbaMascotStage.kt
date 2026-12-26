package me.magnum.melonds.ui.emulator.gbamascot

import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import me.magnum.melonds.ui.emulator.mascot.RindMood
import javax.inject.Inject
import javax.inject.Singleton

/** Joins a GBA game and the mascot's activity on the other screen, which closes itself once there is no [game]. Main thread only. */
@Singleton
class GbaMascotStage @Inject constructor() {

    internal class Game(val moods: Flow<RindMood>, val isAnimated: Boolean, val onTouched: () -> Unit, val onClosed: () -> Unit)

    internal val game = MutableStateFlow<Game?>(null)
}
