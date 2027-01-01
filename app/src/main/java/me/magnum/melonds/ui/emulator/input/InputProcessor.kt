package me.magnum.melonds.ui.emulator.input

import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.InputConfig
import kotlin.math.absoluteValue

class InputProcessor(private val controllerConfiguration: ControllerConfiguration, private val systemInputListener: IInputListener, private val frontendInputListener: IInputListener) : INativeInputListener {

    private val axisStates: Map<Axis, AxisState>
    // What the listeners were told is pressed and not yet released, whichever key or axis did it
    private val heldInputs = mutableSetOf<Input>()

    init {
        val axis = controllerConfiguration.inputMapper.flatMap { inputConfig ->
            listOf(inputConfig.assignment, inputConfig.altAssignment)
        }.mapNotNull { assignment ->
            (assignment as? InputConfig.Assignment.Axis)?.let {
                Axis(it.deviceId, it.axisCode, it.direction)
            }
        }

        axisStates = axis.associateWith { AxisState(0f, false) }
    }

    override fun onKeyEvent(keyEvent: KeyEvent): Boolean {
        return onKey(keyEvent.keyCode, keyEvent.action, keyEvent.repeatCount)
    }

    /** Releases what is held, for when this processor is replaced and won't see the releases. */
    fun releaseHeldInputs() {
        heldInputs.toList().forEach { release(it) }
    }

    // Apart from the event, which unit tests can't make
    internal fun onKey(keyCode: Int, action: Int, repeatCount: Int = 0): Boolean {
        val input = controllerConfiguration.keyToInput(keyCode) ?: return false
        // A held Camera Zoom, Swap screens or fast-forward toggle key acts once, also when it was still held as a menu closed (its next event is then a repeat)
        if ((input == Input.CAMERA_ZOOM || input == Input.SWAP_SCREENS || input == Input.FAST_FORWARD) && action == KeyEvent.ACTION_DOWN && repeatCount > 0) {
            return true
        }
        when (action) {
            KeyEvent.ACTION_DOWN -> press(input)
            KeyEvent.ACTION_UP -> release(input)
            else -> return false
        }
        return true
    }

    private fun press(input: Input) {
        // The lid is a toggle, so letting go of its key changes nothing
        if (input != Input.HINGE) {
            heldInputs.add(input)
        }
        listenerOf(input).onKeyPress(input)
    }

    private fun release(input: Input) {
        heldInputs.remove(input)
        listenerOf(input).onKeyReleased(input)
    }

    private fun listenerOf(input: Input) = if (input.isSystemInput) systemInputListener else frontendInputListener

    override fun onMotionEvent(motionEvent: MotionEvent): Boolean {
        return motionEvent.isFromSource(InputDevice.SOURCE_CLASS_JOYSTICK) && onAxes(motionEvent.deviceId) { motionEvent.getAxisValue(it) }
    }

    internal fun onAxes(deviceId: Int, getAxisValue: (axisCode: Int) -> Float): Boolean {
        val deviceAxis = axisStates.filterKeys { it.deviceId == null || it.deviceId == deviceId }
        deviceAxis.forEach {
            val axis = it.key
            val axisState = it.value

            val newValue = getAxisValue(axis.axisCode)
            val clampedValue = when (axis.direction) {
                InputConfig.Assignment.Axis.Direction.POSITIVE -> newValue.coerceAtLeast(0f)
                InputConfig.Assignment.Axis.Direction.NEGATIVE -> newValue.coerceAtMost(0f)
            }

            if (axisState.shouldToggleFor(newValue = clampedValue)) {
                controllerConfiguration.axisToInput(axis.axisCode, axis.direction)?.let { input ->
                    axisState.active = !axisState.active
                    if (axisState.active) press(input) else release(input)
                }
            }
            axisState.value = clampedValue
        }
        return deviceAxis.isNotEmpty()
    }

    private data class Axis(
        val deviceId: Int?,
        val axisCode: Int,
        val direction: InputConfig.Assignment.Axis.Direction,
    )

    private data class AxisState(
        var value: Float,
        var active: Boolean,
    ) {
        fun shouldToggleFor(newValue: Float): Boolean {
            return if (active) {
                newValue.absoluteValue < 0.5f
            } else {
                newValue.absoluteValue >= 0.5f
            }
        }
    }
}