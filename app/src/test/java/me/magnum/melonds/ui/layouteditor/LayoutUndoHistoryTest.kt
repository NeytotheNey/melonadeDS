package me.magnum.melonds.ui.layouteditor

import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.UUID

class LayoutUndoHistoryTest {

    private val history = LayoutUndoHistory()

    // The opacity stands for any change of the layout
    private fun layout(opacity: Int, id: UUID? = null, name: String? = null): LayoutConfiguration {
        return LayoutConfiguration.newCustom(RomSystem.DS).copy(id = id, name = name, opacity = opacity)
    }

    @Test
    fun undoGoesBackOneChangeAtATime() {
        listOf(1, 2, 3).forEach { history.record(layout(it)) }

        assertEquals(layout(2), history.undo())
        assertTrue(history.canUndo.value)
        assertEquals(layout(1), history.undo())
        assertFalse(history.canUndo.value)
        assertNull(history.undo())
    }

    @Test
    fun theSameLayoutIsNoStep() {
        history.record(layout(1))
        history.record(layout(1))

        assertFalse(history.canUndo.value)
    }

    @Test
    fun recordingTheUndoneLayoutIsNoStep() {
        history.record(layout(1))
        history.record(layout(2))
        val undone = history.undo()!!
        history.record(undone)

        assertFalse(history.canUndo.value)
    }

    @Test
    fun undoAfterASaveKeepsTheNewIdAndName() {
        val id = UUID.randomUUID()
        history.record(layout(1))
        history.record(layout(2))
        history.record(layout(2, id, "Mine"))

        assertEquals(layout(1, id, "Mine"), history.undo())
        assertFalse(history.canUndo.value)
    }

    @Test
    fun aReplacedLayoutKeepsTheStepsBeforeIt() {
        history.record(layout(1))
        history.record(layout(2))
        history.replaceCurrent(layout(3))
        history.record(layout(3))

        assertEquals(layout(1), history.undo())
        assertNull(history.undo())
    }

    @Test
    fun replacingWithTheLayoutBeforeTheStepDropsTheStep() {
        history.record(layout(1))
        history.record(layout(2))
        history.replaceCurrent(layout(1))

        assertFalse(history.canUndo.value)
    }

    @Test
    fun startingAgainForgetsTheSteps() {
        history.record(layout(1))
        history.record(layout(2))
        history.startFrom(layout(2))

        assertFalse(history.canUndo.value)
        assertNull(history.undo())
    }

    @Test
    fun onlyTheLastStepsAreKept() {
        (0..60).forEach { history.record(layout(it)) }

        val undone = generateSequence { history.undo() }.toList()
        assertEquals(50, undone.size)
        assertEquals(layout(10), undone.last())
    }
}
