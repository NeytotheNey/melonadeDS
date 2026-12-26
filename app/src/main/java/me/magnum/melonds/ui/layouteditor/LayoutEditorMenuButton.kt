package me.magnum.melonds.ui.layouteditor

import android.annotation.SuppressLint
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.View
import android.widget.ImageButton
import androidx.core.content.ContextCompat
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget
import kotlin.math.max

private const val FLOATING_MENU_BUTTON_IDLE_ALPHA = 0.6f

/** The editor's floating menu button: a click opens the menu, a touch long press drags its [container], whose position is saved per orientation. */
class LayoutEditorMenuButton(
    private val button: ImageButton,
    // The menu button and the undo button beside it
    private val container: View,
    private val root: View,
    private val layoutTarget: LayoutTarget,
    private val onClick: () -> Unit,
    private val onMoved: () -> Unit,
) {

    private val context get() = button.context
    private var topControlInset = 0
    private var isDraggingFloatingMenuButton = false
    private val preferences = PreferenceManager.getDefaultSharedPreferences(context)

    init {
        setupFloatingMenuButton()
    }

    fun setTopInset(px: Int) {
        if (px != topControlInset) {
            topControlInset = px
            positionFloatingMenuButton()
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupFloatingMenuButton() {
        var downRawX = 0f
        var downRawY = 0f
        var downX = 0f
        var downY = 0f
        var isTouchActive = false

        // Set in code because app:tint isn't applied when inflated in the external display presentation (no AppCompat inflater there)
        button.imageTintList = ContextCompat.getColorStateList(context, R.color.textLayoutEditor)
        container.alpha = FLOATING_MENU_BUTTON_IDLE_ALPHA
        button.setOnClickListener {
            onClick()
        }
        button.setOnLongClickListener {
            // Only start dragging from a touch long press, leaving gamepad and accessibility long presses to the default handling
            if (!isTouchActive) {
                return@setOnLongClickListener false
            }
            isDraggingFloatingMenuButton = true
            container.alpha = 1f
            button.performHapticFeedback(HapticFeedbackConstants.LONG_PRESS)
            true
        }
        // Only handles dragging after a long press, so clicks and long presses still reach the button
        button.setOnTouchListener { _, event ->
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    isTouchActive = true
                    downRawX = event.rawX
                    downRawY = event.rawY
                    downX = container.x
                    downY = container.y
                    false
                }
                MotionEvent.ACTION_MOVE -> {
                    if (isDraggingFloatingMenuButton) {
                        moveFloatingMenuButton(downX + event.rawX - downRawX, downY + event.rawY - downRawY)
                        onMoved()
                        true
                    } else {
                        false
                    }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    if (isDraggingFloatingMenuButton) {
                        if (event.actionMasked == MotionEvent.ACTION_UP) {
                            saveFloatingMenuButtonPosition()
                        } else {
                            // The gesture was taken away, so put the button back where it was
                            moveFloatingMenuButton(downX, downY)
                        }
                        onMoved()
                        container.alpha = FLOATING_MENU_BUTTON_IDLE_ALPHA
                    }
                    isTouchActive = false
                    isDraggingFloatingMenuButton = false
                    false
                }
                else -> false
            }
        }

        root.addOnLayoutChangeListener { _, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom ->
            if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop) {
                positionFloatingMenuButton()
            }
        }
    }

    /** Places the floating menu button at its saved position for the orientation, or top center if never moved. */
    private fun positionFloatingMenuButton() {
        val parentWidth = root.width
        val parentHeight = root.height
        if (parentWidth == 0 || parentHeight == 0 || isDraggingFloatingMenuButton) {
            return
        }

        val keyPrefix = getFloatingMenuButtonKeyPrefix()
        val savedCenterX = preferences.getFloat("${keyPrefix}_x", -1f)
        val savedCenterY = preferences.getFloat("${keyPrefix}_y", -1f)

        val centerX = if (savedCenterX >= 0f) savedCenterX * parentWidth else parentWidth / 2f
        val centerY = if (savedCenterY >= 0f) {
            savedCenterY * parentHeight
        } else {
            topControlInset + button.resources.getDimension(R.dimen.layout_editor_margin) + container.height / 2f
        }
        moveFloatingMenuButton(centerX - container.width / 2f, centerY - container.height / 2f)
    }

    private fun moveFloatingMenuButton(x: Float, y: Float) {
        container.x = x.coerceIn(0f, max(0, root.width - container.width).toFloat())
        container.y = y.coerceIn(0f, max(0, root.height - container.height).toFloat())
    }

    private fun saveFloatingMenuButtonPosition() {
        val parentWidth = root.width
        val parentHeight = root.height
        if (parentWidth == 0 || parentHeight == 0) {
            return
        }

        val keyPrefix = getFloatingMenuButtonKeyPrefix()
        preferences.edit {
            putFloat("${keyPrefix}_x", (container.x + container.width / 2f) / parentWidth)
            putFloat("${keyPrefix}_y", (container.y + container.height / 2f) / parentHeight)
        }
    }

    private fun getFloatingMenuButtonKeyPrefix(): String {
        val orientation = if (root.width > root.height) "landscape" else "portrait"
        val target = if (layoutTarget == LayoutTarget.SECONDARY_SCREEN) "_external" else ""
        return "${PreferenceKeys.LAYOUT_EDITOR_MENU_BUTTON_PREFIX}${target}_$orientation"
    }
}
