package me.magnum.melonds.ui.emulator.companion

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.os.Build
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.View
import androidx.core.view.ViewCompat

/** The companion of [game]: one of its screens, opened by a tap on a box or by itself, over its boxes. A tap that no box or part of a screen takes is a click. */
@SuppressLint("ViewConstructor") // Only made in code
internal class CompanionView<State : Any>(
    context: Context,
    val game: CompanionGame<State>,
    private val onScreenSwitched: (isCloseButtonAtStart: Boolean) -> Unit,
) : View(context) {
    private val painter = game.createPainter(context)
    private val screens = game.createScreens()
    private var state: State? = null
    private var openIndex = MAIN_SCREEN
    private val screenSwitch = ScreenSwitch()

    private val openScreen get() = screens[openIndex]

    private val gestures = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(event: MotionEvent) = true

        override fun onSingleTapUp(event: MotionEvent): Boolean {
            tap(event.x, event.y)
            return true
        }
    }).apply {
        setIsLongpressEnabled(false)
        // The listener above is one for double taps too, which would swallow the second of two quick taps
        setOnDoubleTapListener(null)
    }

    init {
        setBackgroundColor(painter.theme.backdrop)
        isFocusable = false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            requestedFrameRate = MAX_FPS
        }
        ViewCompat.addAccessibilityAction(this, context.getString(game.switchLabel)) { _, _ ->
            switchByPlayer((openIndex + 1) % screens.size)
            true
        }
        screens.forEach(::addScreen)
        resize(width, height)
        updateDescription()
    }

    private fun addScreen(screen: CompanionScreen<State>) {
        screen.onChanged = ::refresh
        val action = screen.action ?: return
        ViewCompat.addAccessibilityAction(this, context.getString(action.label)) { _, _ ->
            val isOpen = screen === openScreen
            if (isOpen) {
                action.run()
            }
            isOpen
        }
    }

    /** Shows the running game until it is canceled. */
    suspend fun followGame() = game.observe().collect { show(it) }

    fun show(newState: State) {
        val oldState = state
        state = newState
        val newIndex = screenSwitch.update(game.getAutomaticScreen(newState), openIndex)
        if (newIndex != openIndex) {
            open(newIndex)
        } else if (openScreen.getContent(newState) != openScreen.getContent(oldState) || game.getBoxes(newState) != game.getBoxes(oldState)) {
            refresh()
        }
    }

    private fun switchByPlayer(index: Int) {
        screenSwitch.onPlayerSwitched()
        open(index)
    }

    private fun open(index: Int) {
        openIndex = index
        refresh()
        onScreenSwitched(openScreen.isCloseButtonAtStart)
    }

    private fun refresh() {
        updateDescription()
        invalidate()
    }

    private fun tap(x: Float, y: Float) {
        if (openScreen.tap(x, y)) {
            return
        }
        val index = painter.layout.findBox(x, y)?.let { game.getBoxes(state)[it].screen }
        when (index) {
            null -> performClick()
            openIndex -> switchByPlayer(MAIN_SCREEN)
            else -> switchByPlayer(index)
        }
    }

    @SuppressLint("ClickableViewAccessibility") // tap() calls performClick()
    override fun onTouchEvent(event: MotionEvent) = gestures.onTouchEvent(event)

    override fun performClick(): Boolean {
        openScreen.click()
        return super.performClick()
    }

    private fun updateDescription() {
        val description = openScreen.describe(context, state)
        if (description != contentDescription) {
            contentDescription = description
        }
    }

    override fun onSizeChanged(width: Int, height: Int, oldWidth: Int, oldHeight: Int) {
        super.onSizeChanged(width, height, oldWidth, oldHeight)
        resize(width, height)
    }

    private fun resize(width: Int, height: Int) {
        painter.resize(width, height)
        screens.forEach { it.resize(painter.layout) }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        painter.drawMainPanel(canvas)
        openScreen.draw(canvas, painter, state)
        painter.drawBoxesPanel(canvas)
        painter.layout.boxes.zip(game.getBoxes(state)) { area, box -> painter.drawBox(canvas, area, box, isOpen = box.screen == openIndex) }
    }

    private companion object {
        const val MAIN_SCREEN = 0
        const val MAX_FPS = 30f
    }
}
