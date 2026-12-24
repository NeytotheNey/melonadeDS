package me.magnum.melonds.ui.romlist.ui

import android.net.FakeUri
import androidx.compose.runtime.BroadcastFrameClock
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.yield
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import org.junit.Assert.assertNotSame
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Test

class ArtWipeTest {

    private val a = game("a")
    private val b = game("b")
    private val c = game("c")
    private val clock = BroadcastFrameClock()
    private var time = 0L

    private fun game(name: String) = ShownGame(
        rom = Rom(name, "", name, FakeUri(name), parentTreeUri = null, config = RomConfig(), isDsiWareTitle = false, retroAchievementsHash = ""),
        title = name,
    )

    private fun CoroutineScope.show(wipe: ArtWipe, game: ShownGame, wipes: Boolean = true): Job {
        return launch(clock, CoroutineStart.UNDISPATCHED) { wipe.show(game, wipes) }
    }

    private suspend fun frames(count: Int) = repeat(count) {
        time += 16_000_000
        clock.sendFrame(time)
        yield()
    }

    @Test
    fun theRightEdgeShowsTheLastGameUntilTheWipeEnds() = runBlocking {
        val wipe = ArtWipe(a)
        val job = show(wipe, b)
        frames(3)
        assertSame(b, wipe.top.game)
        assertSame(a, wipe.gameAtRight)

        frames(30)
        job.join()
        assertSame(b, wipe.gameAtRight)
        assertNull(wipe.under)
    }

    @Test
    fun fastStepsKeepTheFirstGameAtTheRightEdge() = runBlocking {
        val wipe = ArtWipe(a)
        val first = show(wipe, b)
        frames(3)
        first.cancelAndJoin()
        val second = show(wipe, c)
        frames(3)
        assertSame(a, wipe.gameAtRight)

        frames(30)
        second.join()
        assertSame(c, wipe.gameAtRight)
    }

    @Test
    fun aGameThatComesBackDuringItsWipeGoesOnWithItsName() = runBlocking {
        val wipe = ArtWipe(a)
        val scroll = wipe.top.scroll
        val first = show(wipe, b)
        frames(3)
        assertNotSame(scroll, wipe.top.scroll)
        first.cancelAndJoin()
        val second = show(wipe, a)
        assertSame(scroll, wipe.top.scroll)
        assertSame(scroll, wipe.under?.scroll)

        frames(30)
        second.join()
        assertSame(scroll, wipe.top.scroll)
    }

    @Test
    fun withoutEffectsTheGameChangesAtOnceAndStartsItsNameOver() = runBlocking {
        val wipe = ArtWipe(a)
        val scroll = wipe.top.scroll
        show(wipe, b, wipes = false).join()
        assertSame(b, wipe.gameAtRight)
        assertNotSame(scroll, wipe.top.scroll)
    }
}
