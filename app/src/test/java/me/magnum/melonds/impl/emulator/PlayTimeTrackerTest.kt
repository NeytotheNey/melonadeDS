package me.magnum.melonds.impl.emulator

import android.net.FakeUri
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import org.junit.Assert.assertEquals
import org.junit.Test
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlin.time.TestTimeSource

class PlayTimeTrackerTest {

    private val time = TestTimeSource()
    private val saved = mutableListOf<Pair<String, Duration>>()
    private val tracker = PlayTimeTracker(time) { rom, playTime -> saved.add(rom.name to playTime) }

    private fun rom(name: String) = Rom(
        name = name,
        developerName = "Dev",
        fileName = "$name.nds",
        uri = FakeUri(name),
        parentTreeUri = FakeUri("roms"),
        config = RomConfig(),
        isDsiWareTitle = false,
        retroAchievementsHash = name,
    )

    @Test
    fun aStopSavesTheTimeSinceTheStart() {
        tracker.start(rom("a"))
        time += 10.seconds
        tracker.stop()

        assertEquals(listOf("a" to 10.seconds), saved)
    }

    @Test
    fun aLongPartIsSavedAtThePauseAndThePausedTimeDoesNotCount() {
        tracker.start(rom("a"))
        time += 30.seconds
        tracker.pause()
        assertEquals(listOf("a" to 30.seconds), saved)

        time += 100.seconds
        tracker.resume()
        time += 5.seconds
        tracker.stop()

        assertEquals(listOf("a" to 30.seconds, "a" to 5.seconds), saved)
    }

    @Test
    fun aShortPartIsNotSavedAtThePauseButAtTheStop() {
        tracker.start(rom("a"))
        time += 20.seconds
        // A quick save
        tracker.pause()
        time += 1.seconds
        tracker.resume()
        assertEquals(emptyList<Pair<String, Duration>>(), saved)

        time += 5.seconds
        tracker.stop()

        assertEquals(listOf("a" to 25.seconds), saved)
    }

    @Test
    fun shortPartsAddUpAndAreSavedOnceTogether() {
        tracker.start(rom("a"))
        repeat(4) {
            time += 10.seconds
            tracker.pause()
            time += 100.seconds
            tracker.resume()
        }

        // At the third pause; the fourth part waits for the next save
        assertEquals(listOf("a" to 30.seconds), saved)
    }

    @Test
    fun aSecondPauseSavesNothing() {
        tracker.start(rom("a"))
        time += 40.seconds
        // The pause menu, then Home, then an exit
        tracker.pause()
        time += 40.seconds
        tracker.pause()
        time += 40.seconds
        tracker.stop()

        assertEquals(listOf("a" to 40.seconds), saved)
    }

    @Test
    fun aResumeOfARunningGameKeepsTheTimeSoFar() {
        tracker.start(rom("a"))
        time += 10.seconds
        // onResume() after the launch, or a reset
        tracker.resume()
        time += 5.seconds
        tracker.stop()

        assertEquals(listOf("a" to 15.seconds), saved)
    }

    @Test
    fun aSaveCountsEachPartOnce() {
        tracker.start(rom("a"))
        time += 10.seconds
        tracker.save()
        time += 5.seconds
        tracker.stop()

        assertEquals(listOf("a" to 10.seconds, "a" to 5.seconds), saved)
    }

    @Test
    fun aSaveWhilePausedSavesTheShortPartAndDoesNotResume() {
        tracker.start(rom("a"))
        time += 10.seconds
        tracker.pause()
        time += 40.seconds
        tracker.save()
        assertEquals(listOf("a" to 10.seconds), saved)

        time += 40.seconds
        tracker.stop()

        assertEquals(listOf("a" to 10.seconds), saved)
    }

    @Test
    fun theFirmwareAfterAGameCountsForNothing() {
        tracker.start(rom("a"))
        time += 10.seconds
        tracker.stop()
        saved.clear()
        // The firmware never calls start(), but it is paused, resumed and stopped as a game is
        tracker.resume()
        time += 10.seconds
        tracker.save()
        tracker.pause()
        tracker.stop()

        assertEquals(emptyList<Pair<String, Duration>>(), saved)
    }

    @Test
    fun theNextGameGetsOnlyItsOwnTime() {
        tracker.start(rom("a"))
        time += 10.seconds
        tracker.stop()
        time += 100.seconds
        tracker.start(rom("b"))
        time += 5.seconds
        tracker.stop()

        assertEquals(listOf("a" to 10.seconds, "b" to 5.seconds), saved)
    }
}
