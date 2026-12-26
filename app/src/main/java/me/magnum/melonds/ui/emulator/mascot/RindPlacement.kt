package me.magnum.melonds.ui.emulator.mascot

import kotlin.math.PI
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/** Fits Rind into a view of any shape, with room for a slow drift that keeps him from burning into the screen. */
internal class RindPlacement {
    /** Pixels per unit of the drawing. */
    var scale = 0f
        private set
    /** From his resting place to the view's bottom edge, in the drawing's units. */
    var bottomEdge = 0.0
        private set

    private var centerX = 0f
    private var centerY = 0f
    private var maxDrift = 0f

    fun fit(width: Int, height: Int, maxDrift: Float) {
        this.maxDrift = maxDrift
        // At least one pixel, for a view that isn't laid out yet
        val fitWidth = max(1f, width - 2 * maxDrift)
        val fitHeight = max(1f, height - 2 * maxDrift)
        scale = min(fitWidth / (2 * HALF_WIDTH), fitHeight / (ABOVE_CENTER + BELOW_CENTER))
        centerX = width / 2f
        centerY = max(height * CENTER_HEIGHT, maxDrift + ABOVE_CENTER * scale)
        bottomEdge = ((height - centerY) / scale).toDouble()
    }

    fun getX(clock: Double) = centerX + drift(clock, DRIFT_X_PERIOD)

    fun getY(clock: Double) = centerY + drift(clock, DRIFT_Y_PERIOD)

    // Two periods, so he doesn't go over the same line each time
    private fun drift(clock: Double, period: Double) = maxDrift * sin(2 * PI * clock / period).toFloat()

    companion object {
        // What he and his ears reach at most, but for the peek
        const val HALF_WIDTH = 440f
        const val ABOVE_CENTER = 560f
        const val BELOW_CENTER = 340f
        // A little below the middle, as his ears stand up
        private const val CENTER_HEIGHT = 0.586f
        private const val DRIFT_X_PERIOD = 60.0
        private const val DRIFT_Y_PERIOD = 84.0
    }
}
