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
    private val painter = CompanionPainter(context, game.theme)
    private val screens = game.createScreens()
    private var layout = CompanionLayout(0, 0)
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
        setBackgroundColor(game.theme.backdrop)
        isFocusable = false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            requestedFrameRate = MAX_FPS
        }
        ViewCompat.addAccessibilityAction(this, context.getString(game.switchLabel)) { _, _ ->
            switchByPlayer((openIndex + 1) % screens.size)
            true
        }
        screens.forEach(::addScreen)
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
        val index = layout.findBox(x, y)?.let { game.getBoxes(state)[it].screen }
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
        layout = CompanionLayout(width, height)
        screens.forEach { it.resize(layout) }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        drawPanel(canvas, layout.mainPanel)
        openScreen.draw(canvas, painter, state)
        drawPanel(canvas, layout.boxesPanel)
        layout.boxes.zip(game.getBoxes(state)) { area, box -> drawBox(canvas, area, box) }
    }

    private fun drawPanel(canvas: Canvas, area: CompanionArea) {
        val theme = game.theme
        val edge = layout.px(1f)
        painter.fill(canvas, area, theme.frame, edge, theme.frameEdge)
        painter.fill(canvas, area.inset(layout.px(4f)), theme.panel, edge, theme.frameEdge)
    }

    private fun drawBox(canvas: Canvas, area: CompanionArea, box: CompanionBox) {
        val padding = layout.px(BOX_PADDING)
        if (box.screen == openIndex) {
            painter.fill(canvas, area.inset(-layout.px(1f)), game.theme.highlight)
        }
        painter.fill(canvas, area, game.theme.dark)
        painter.drawText(canvas, box.label, (area.left + padding).toFloat(), area.centerY, game.theme.boxLabel, layout.fontPixel)
        painter.drawText(canvas, box.value ?: "-", (area.right - padding).toFloat(), area.centerY, box.valueColor, layout.fontPixel, isAtEnd = true)
    }

    private companion object {
        const val MAIN_SCREEN = 0
        const val MAX_FPS = 30f

        // In units
        const val BOX_PADDING = 6f
    }
}
