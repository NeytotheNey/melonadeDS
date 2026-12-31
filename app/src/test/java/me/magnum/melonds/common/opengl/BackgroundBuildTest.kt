package me.magnum.melonds.common.opengl

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.concurrent.CountDownLatch
import kotlin.concurrent.thread

/** A result is taken or destroyed exactly once, whenever its owner lets go of it. */
class BackgroundBuildTest {

    private val destroyed = mutableListOf<String>()
    private var builds = 0

    private fun build(result: String?) = BackgroundBuild({ builds++; result }, { destroyed += it })

    @Test
    fun theOwnerTakesTheResult() {
        val build = build("program")
        assertFalse(build.isFinished())
        build.run()
        assertTrue(build.isFinished())
        assertEquals("program", build.take())
        build.drop()
        assertTrue(destroyed.isEmpty())
    }

    @Test
    fun aFailureIsAResultToo() {
        val build = build(null)
        build.run()
        assertTrue(build.isFinished())
        assertNull(build.take())
    }

    @Test
    fun aRefusedBuildRunsAtTheOwners() {
        val build = build("program")
        build.refuse()
        assertEquals(0, builds)
        assertTrue(build.isFinished())
        assertEquals("program", build.take())
        assertEquals(1, builds)
    }

    @Test
    fun aBuildDroppedBeforeItRunsBuildsNothing() {
        val build = build("program")
        build.drop()
        build.run()
        build.refuse()
        assertFalse(build.isFinished())
        assertEquals(0, builds)
    }

    @Test
    fun aFinishedBuildThatIsDroppedIsDestroyed() {
        val build = build("program")
        build.run()
        build.drop()
        assertEquals(listOf("program"), destroyed)
    }

    @Test
    fun aBuildDroppedWhileItRunsIsDestroyedOnItsThread() {
        val hasStarted = CountDownLatch(1)
        val mayFinish = CountDownLatch(1)
        var destroyer: Thread? = null
        val build = BackgroundBuild({
            hasStarted.countDown()
            mayFinish.await()
            "program"
        }, { destroyer = Thread.currentThread() })
        val worker = thread { build.run() }
        hasStarted.await()
        // Returns while the build still runs
        build.drop()
        mayFinish.countDown()
        worker.join()
        assertEquals(worker, destroyer)
        assertNull(build.take())
    }
}
