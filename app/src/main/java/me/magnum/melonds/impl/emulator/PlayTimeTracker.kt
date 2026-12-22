package me.magnum.melonds.impl.emulator

import me.magnum.melonds.domain.model.rom.Rom
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlin.time.TimeMark
import kotlin.time.TimeSource

/** Measures how long the running game is unpaused; [addPlayTime] gets each part once, on a long enough pause, a stop and each [save]. */
class PlayTimeTracker(
    private val timeSource: TimeSource = TimeSource.Monotonic,
    private val addPlayTime: (Rom, Duration) -> Unit,
) {

    private companion object {
        // Each quick save and quick load pauses the game, and each write saves the whole library file
        val MIN_PAUSE_SAVE = 30.seconds
    }

    private var rom: Rom? = null
    // Null while paused or without a game
    private var runningSince: TimeMark? = null
    // Measured before runningSince, but not handed over yet
    private var unsaved = Duration.ZERO

    /** [rom] has started, unpaused. */
    @Synchronized
    fun start(rom: Rom) {
        this.rom = rom
        runningSince = timeSource.markNow()
    }

    /** Does nothing for a game that already runs, or without one (the firmware). */
    @Synchronized
    fun resume() {
        if (rom != null && runningSince == null) {
            runningSince = timeSource.markNow()
        }
    }

    /** Keeps an unsaved time under [MIN_PAUSE_SAVE] for the next save. */
    @Synchronized
    fun pause() {
        measure()
        runningSince = null
        if (unsaved >= MIN_PAUSE_SAVE) {
            save()
        }
    }

    @Synchronized
    fun stop() {
        pause()
        save()
        rom = null
    }

    /** Hands over all unsaved time; a running game goes on being measured. */
    @Synchronized
    fun save() {
        measure()
        val currentRom = rom ?: return
        if (unsaved.isPositive()) {
            addPlayTime(currentRom, unsaved)
            unsaved = Duration.ZERO
        }
    }

    private fun measure() {
        val start = runningSince ?: return
        unsaved += start.elapsedNow()
        runningSince = timeSource.markNow()
    }
}
