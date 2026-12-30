package me.magnum.melonds.ui.emulator.input

import me.magnum.melonds.common.vibration.TouchVibrator
import me.magnum.melonds.domain.model.Input

/** With [swapped], A and B trade places, and so do X and Y. */
class ButtonsInputHandler(
    inputListener: IInputListener,
    enableHapticFeedback: Boolean,
    touchVibrator: TouchVibrator,
    spacing: Float,
    private val swapped: Boolean = false,
) : MultiButtonInputHandler(inputListener, enableHapticFeedback, touchVibrator, spacing) {
    override fun getTopInput() = if (swapped) Input.Y else Input.X
    override fun getLeftInput() = if (swapped) Input.X else Input.Y
    override fun getBottomInput() = if (swapped) Input.A else Input.B
    override fun getRightInput() = if (swapped) Input.B else Input.A
}