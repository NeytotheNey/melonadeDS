package me.magnum.melonds.common.opengl

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The builds the Lua effects' programs start; what they build needs GL. */
class EffectProgramsTest {

    private val started = mutableListOf<BackgroundBuild<*>>()
    private val programs = EffectPrograms { started += it }

    @Test
    fun askingAgainStartsNoOtherBuild() {
        repeat(3) { assertEquals(BuildState.PENDING, programs.ask(ProgramSet.SUN)) }
        assertNull(programs.get(ProgramSet.SUN))
        assertEquals(1, started.size)
        programs.ask(ProgramSet.SHADE)
        assertEquals(2, started.size)
    }

    @Test
    fun onlyWhatWasAskedForIsPending() {
        assertFalse(programs.isReady(ProgramSet.SUN))
        assertTrue(started.isEmpty())
        assertFalse(programs.isPending)
        programs.ask(ProgramSet.SUN)
        assertTrue(programs.isPending)
        programs.isPending = false
        // Not wanted anymore, so the frame is whole without it
        programs.isReady(ProgramSet.SUN)
        assertFalse(programs.isPending)
    }

    @Test
    fun deletingDropsTheBuildsThatWait() {
        programs.ask(ProgramSet.SUN)
        programs.delete()
        // Would need GL if it still built
        started.single().run()
    }
}
