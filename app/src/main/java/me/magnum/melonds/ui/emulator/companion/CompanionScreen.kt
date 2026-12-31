package me.magnum.melonds.ui.emulator.companion

import android.content.Context
import android.graphics.Canvas
import androidx.annotation.StringRes

/** An action of a screen for TalkBack, which works while that screen is open. */
internal class CompanionAction(@param:StringRes val label: Int, val run: () -> Unit)

/** One of a companion's screens, above its boxes; it keeps what the player picked on it while another one is open. */
internal abstract class CompanionScreen<State : Any> {
    /** Whether the close button is at the start corner while this is open, as the end corner has something to tap. */
    open val isCloseButtonAtStart = false
    open val action: CompanionAction? = null

    /** Set by the view, for a change that didn't come with a new state. */
    var onChanged: () -> Unit = {}

    protected lateinit var layout: CompanionLayout
        private set

    /** Before the first drawing or touch too. */
    open fun resize(newLayout: CompanionLayout) {
        layout = newLayout
    }

    /** The part of [state] that is drawn and described, to tell whether a new one changes anything. */
    abstract fun getContent(state: State?): Any?

    abstract fun draw(canvas: Canvas, painter: CompanionPainter, state: State?)

    /** For TalkBack. */
    abstract fun describe(context: Context, state: State?): String

    /** Whether something on the screen took the touch. */
    open fun tap(x: Float, y: Float) = false

    /** A tap that nothing took. */
    open fun click() {}
}
