package me.magnum.melonds.impl.emulator

import me.magnum.melonds.domain.model.rom.Rom
import kotlin.time.Duration
import kotlin.time.TimeMark
import kotlin.time.TimeSource

/** Measures how long the running game is unpaused; [addPlayTime] gets each part once, on a pause, a stop and each [save]. */
class PlayTimeTracker(
    private val timeSource: TimeSource = TimeSource.Monotonic,
    private val addPlayTime: (Rom, Duration) -> Unit,
) {

    private var rom: Rom? = null
    // The start of the part not handed over yet; null while paused or without a game
    private var unsavedSince: TimeMark? = null

    /** [rom] has started, unpaused. */
    @Synchronized
    fun start(rom: Rom) {
        this.rom = rom
        unsavedSince = timeSource.markNow()
    }

    /** Does nothing for a game that already runs, or without one (the firmware). */
    @Synchronized
    fun resume() {
        if (rom != null && unsavedSince == null) {
            unsavedSince = timeSource.markNow()
        }
    }

    @Synchronized
    fun pause() {
        save()
        unsavedSince = null
    }

    @Synchronized
    fun stop() {
        pause()
        rom = null
    }

    /** Hands over the time since the last call and goes on measuring; does nothing while paused. */
    @Synchronized
    fun save() {
        val currentRom = rom ?: return
        val start = unsavedSince ?: return
        unsavedSince = timeSource.markNow()
        addPlayTime(currentRom, start.elapsedNow())
    }
}
