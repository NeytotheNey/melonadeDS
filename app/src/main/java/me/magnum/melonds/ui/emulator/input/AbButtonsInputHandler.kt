package me.magnum.melonds.ui.emulator.input

import android.annotation.SuppressLint
import android.view.MotionEvent
import android.view.View
import me.magnum.melonds.common.vibration.TouchVibrator
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.ui.common.view.PressedInputsView
import me.magnum.melonds.ui.common.view.RaisedButtons
import kotlin.math.hypot

/** The GBA's A and B: a touch presses the nearer button, or both on the band between them, so A+B works with one finger. With [swapped], they trade places. */
class AbButtonsInputHandler(
    inputListener: IInputListener,
    enableHapticFeedback: Boolean,
    touchVibrator: TouchVibrator,
    spacing: Float,
    private val swapped: Boolean,
) : FeedbackInputHandler(inputListener, enableHapticFeedback, touchVibrator) {

    private companion object {
        // Half the width of the band, in design units, where a touch is about as near to both buttons
        const val BOTH_BAND = 40f
    }

    private val designSize = RaisedButtons.spacedDesignSize(spacing)
    private val rightCenterX = RaisedButtons.abRightCenterX(spacing)
    private val leftCenterY = RaisedButtons.abLeftCenterY(spacing)

    private val trackedPointerIds = mutableSetOf<Int>()
    private var isAPressed = false
    private var isBPressed = false
    private val pressedInputs = mutableListOf<Input>()

    // Game buttons, pressed and held, not clicked
    @SuppressLint("ClickableViewAccessibility")
    override fun onTouch(v: View, event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val index = event.actionIndex
                if (event.getX(index) >= 0f && event.getX(index) < v.width && event.getY(index) >= 0f && event.getY(index) < v.height) {
                    trackedPointerIds.add(event.getPointerId(index))
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> trackedPointerIds.remove(event.getPointerId(event.actionIndex))
            MotionEvent.ACTION_CANCEL -> trackedPointerIds.clear()
        }

        var aPressed = false
        var bPressed = false
        val liftedIndex = if (event.actionMasked == MotionEvent.ACTION_UP || event.actionMasked == MotionEvent.ACTION_POINTER_UP) event.actionIndex else -1
        for (index in 0 until event.pointerCount) {
            if (index == liftedIndex || event.getPointerId(index) !in trackedPointerIds) {
                continue
            }
            val x = event.getX(index) * designSize / v.width
            val y = event.getY(index) * designSize / v.height
            val toRight = hypot(x - rightCenterX, y - RaisedButtons.AB_RIGHT_CENTER_Y)
            val toLeft = hypot(x - RaisedButtons.AB_LEFT_CENTER_X, y - leftCenterY)
            val toA = if (swapped) toLeft else toRight
            val toB = if (swapped) toRight else toLeft
            aPressed = aPressed || toA <= toB + BOTH_BAND
            bPressed = bPressed || toB <= toA + BOTH_BAND
        }

        val changed = updateInput(Input.A, isAPressed, aPressed) or updateInput(Input.B, isBPressed, bPressed)
        if (changed) {
            val isRelease = (isAPressed && !aPressed) || (isBPressed && !bPressed)
            performHapticFeedback(v, if (isRelease) HapticFeedbackType.KEY_RELEASE else HapticFeedbackType.KEY_PRESS)
            isAPressed = aPressed
            isBPressed = bPressed
            pressedInputs.clear()
            if (aPressed) pressedInputs.add(Input.A)
            if (bPressed) pressedInputs.add(Input.B)
            (v as? PressedInputsView)?.setPressedInputs(pressedInputs)
        }
        return true
    }

    private fun updateInput(input: Input, wasPressed: Boolean, isPressed: Boolean): Boolean {
        if (wasPressed == isPressed) {
            return false
        }
        if (isPressed) {
            inputListener.onKeyPress(input)
        } else {
            inputListener.onKeyReleased(input)
        }
        return true
    }
}
