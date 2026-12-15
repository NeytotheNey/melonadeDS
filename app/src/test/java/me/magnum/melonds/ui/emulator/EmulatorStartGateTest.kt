package me.magnum.melonds.ui.emulator

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class EmulatorStartGateTest {

    private val gate = EmulatorStartGate()
    private val started = mutableListOf<String>()

    @Test
    fun aSessionAloneStartsAtOnce() {
        assertTrue(gate.open("a") { started += "a" })

        assertEquals(listOf("a"), started)
    }

    @Test
    fun aNewSessionWaitsUntilTheOldOneIsReleased() {
        gate.open("old") { started += "old" }
        assertFalse(gate.open("new") { started += "new" })
        assertEquals(listOf("old"), started)

        gate.release("old")

        assertEquals(listOf("old", "new"), started)
    }

    @Test
    fun aSessionStartsOnlyOnce() {
        gate.open("old") { started += "old" }
        gate.open("new") { started += "new" }
        gate.release("old")
        gate.release("other")

        assertEquals(listOf("old", "new"), started)
    }

    @Test
    fun aWaitingSessionReleasedBeforeTheOldOneNeverStarts() {
        gate.open("old") { started += "old" }
        gate.open("new") { started += "new" }
        gate.release("new")
        gate.release("old")

        assertEquals(listOf("old"), started)
    }

    @Test
    fun aSessionAfterAllWereReleasedStartsAtOnce() {
        gate.open("old") { started += "old" }
        gate.release("old")
        gate.open("new") { started += "new" }

        assertEquals(listOf("old", "new"), started)
    }
}
