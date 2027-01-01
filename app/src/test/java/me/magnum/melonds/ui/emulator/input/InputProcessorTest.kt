package me.magnum.melonds.ui.emulator.input

import android.view.KeyEvent
import android.view.MotionEvent
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.InputConfig
import me.magnum.melonds.domain.model.InputConfig.Assignment.Axis.Direction
import me.magnum.melonds.domain.model.Point
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class InputProcessorTest {

    private class RecordingListener(private val name: String, private val log: MutableList<String>) : IInputListener {
        override fun onKeyPress(key: Input) {
            log.add("$name +$key")
        }

        override fun onKeyReleased(key: Input) {
            log.add("$name -$key")
        }

        override fun onTouch(point: Point) = Unit
    }

    private val log = mutableListOf<String>()

    private fun key(keyCode: Int) = InputConfig.Assignment.Key(null, keyCode)
    private fun axis(axisCode: Int, direction: Direction) = InputConfig.Assignment.Axis(null, axisCode, direction)

    private val processor = InputProcessor(
        ControllerConfiguration(
            listOf(
                InputConfig(Input.A, key(KeyEvent.KEYCODE_BUTTON_A), key(KeyEvent.KEYCODE_BUTTON_C)),
                InputConfig(Input.LEFT, axis(MotionEvent.AXIS_HAT_X, Direction.NEGATIVE), axis(MotionEvent.AXIS_X, Direction.NEGATIVE)),
                InputConfig(Input.HINGE, key(KeyEvent.KEYCODE_BUTTON_THUMBL)),
                InputConfig(Input.FAST_FORWARD_HOLD, axis(MotionEvent.AXIS_GAS, Direction.POSITIVE)),
                InputConfig(Input.MICROPHONE, key(KeyEvent.KEYCODE_BUTTON_L2)),
                InputConfig(Input.SWAP_SCREENS, key(KeyEvent.KEYCODE_BUTTON_R2)),
            )
        ),
        RecordingListener("system", log),
        RecordingListener("frontend", log),
    )

    private fun down(keyCode: Int, repeatCount: Int = 0) = processor.onKey(keyCode, KeyEvent.ACTION_DOWN, repeatCount)
    private fun up(keyCode: Int) = processor.onKey(keyCode, KeyEvent.ACTION_UP)
    private fun axes(vararg values: Pair<Int, Float>) = processor.onAxes(deviceId = 1) { values.toMap()[it] ?: 0f }

    private fun releasedByReplacement(): List<String> {
        log.clear()
        processor.releaseHeldInputs()
        return log.toList()
    }

    @Test
    fun keysAndAxesPressAndReleaseTheirInputs() {
        assertTrue(down(KeyEvent.KEYCODE_BUTTON_A))
        assertTrue(up(KeyEvent.KEYCODE_BUTTON_A))
        assertTrue(axes(MotionEvent.AXIS_X to -0.9f))
        assertTrue(axes(MotionEvent.AXIS_X to -0.8f))
        assertTrue(axes())
        assertTrue(down(KeyEvent.KEYCODE_BUTTON_L2))
        assertFalse(down(KeyEvent.KEYCODE_BUTTON_Y))
        assertFalse(processor.onKey(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.ACTION_MULTIPLE))

        assertEquals(listOf("system +A", "system -A", "system +LEFT", "system -LEFT", "frontend +MICROPHONE"), log)
    }

    @Test
    fun aHeldSwapScreensKeyActsOnce() {
        down(KeyEvent.KEYCODE_BUTTON_R2)
        assertTrue(down(KeyEvent.KEYCODE_BUTTON_R2, repeatCount = 1))

        assertEquals(listOf("frontend +SWAP_SCREENS"), log)
    }

    @Test
    fun replacementReleasesHeldKeysAndAxes() {
        down(KeyEvent.KEYCODE_BUTTON_A)
        down(KeyEvent.KEYCODE_BUTTON_A, repeatCount = 1)
        down(KeyEvent.KEYCODE_BUTTON_L2)
        axes(MotionEvent.AXIS_X to -1f, MotionEvent.AXIS_GAS to 1f)

        assertEquals(setOf("system -A", "system -LEFT", "frontend -FAST_FORWARD_HOLD", "frontend -MICROPHONE"), releasedByReplacement().toSet())
        assertEquals(4, log.size)
        // A second time there is nothing left to release
        assertEquals(emptyList<String>(), releasedByReplacement())
    }

    @Test
    fun whatWasLetGoIsNotReleasedAgain() {
        down(KeyEvent.KEYCODE_BUTTON_A)
        up(KeyEvent.KEYCODE_BUTTON_A)
        axes(MotionEvent.AXIS_X to -1f)
        axes()

        assertEquals(emptyList<String>(), releasedByReplacement())
    }

    @Test
    fun anInputHeldTwiceIsReleasedOnce() {
        down(KeyEvent.KEYCODE_BUTTON_A)
        down(KeyEvent.KEYCODE_BUTTON_C)
        axes(MotionEvent.AXIS_X to -1f, MotionEvent.AXIS_HAT_X to -1f)

        assertEquals(listOf("system -A", "system -LEFT"), releasedByReplacement())
    }

    @Test
    fun theLidStaysAsItIs() {
        down(KeyEvent.KEYCODE_BUTTON_THUMBL)

        assertEquals(emptyList<String>(), releasedByReplacement())
    }
}
