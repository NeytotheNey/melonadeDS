package me.magnum.melonds.ui.layouteditor

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import me.magnum.melonds.domain.model.layout.LayoutConfiguration

private const val MAX_UNDO_STEPS = 50

/** What the edited layout was before each change; its id and name aren't part of a change, so undo keeps the latest ones. */
internal class LayoutUndoHistory {
    private val steps = ArrayDeque<LayoutConfiguration>()
    private var current: LayoutConfiguration? = null

    private val _canUndo = MutableStateFlow(false)
    val canUndo = _canUndo.asStateFlow()

    /** Forgets every step and goes on from [configuration]. */
    fun startFrom(configuration: LayoutConfiguration) {
        steps.clear()
        current = configuration
        _canUndo.value = false
    }

    /** Goes on from [configuration] without a step for it, for a change that isn't the user's. */
    fun replaceCurrent(configuration: LayoutConfiguration) {
        current = configuration
        // The change led back to the layout before it, so its step would do nothing
        if (steps.lastOrNull() == configuration) {
            steps.removeLast()
            _canUndo.value = steps.isNotEmpty()
        }
    }

    /** Goes on from [configuration], with a step back to the layout before it if they differ. */
    fun record(configuration: LayoutConfiguration) {
        val previous = current
        current = configuration
        if (previous == null || previous.withIdentityOf(configuration) == configuration) return

        steps.addLast(previous)
        if (steps.size > MAX_UNDO_STEPS) {
            steps.removeFirst()
        }
        _canUndo.value = true
    }

    /** Takes the last step back and returns the layout to show, or null if there is no step. */
    fun undo(): LayoutConfiguration? {
        val latest = current ?: return null
        val restored = steps.removeLastOrNull()?.withIdentityOf(latest) ?: return null
        current = restored
        _canUndo.value = steps.isNotEmpty()
        return restored
    }

    private fun LayoutConfiguration.withIdentityOf(other: LayoutConfiguration) = copy(id = other.id, name = other.name)
}
