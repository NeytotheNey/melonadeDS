package me.magnum.melonds.domain.model.render

/** What a script's melon.screen.tilt_shift() asks for; immutable so the render thread reads it lock-free. */
data class TiltShift(
    val top: Float,
    val bottom: Float,
    val center: Float,
    val width: Float,
    val radius: Float,
    val saturation: Float = 1f,
    val contrast: Float = 1f,
    val color: Float? = null,
) {
    /** Where the sharp band starts and ends, as fractions of the screen's height from the top. */
    val bandTop = (center - width / 2f).coerceAtLeast(0f)
    val bandBottom = (center + width / 2f).coerceAtMost(1f)

    /** The blur's radius at the top and bottom edges in DS pixels; 0 when the band leaves no room. */
    val topRadius = if (bandTop > 0f) radius * top else 0f
    val bottomRadius = if (bandBottom < 1f) radius * bottom else 0f

    /** Whether there is any blur to draw; without it only the color pass runs. */
    val hasBlur get() = topRadius > 0f || bottomRadius > 0f

    /** The color multipliers; they follow [color], or the stronger band's blur when there is none. */
    val appliedSaturation = 1f + (saturation - 1f) * (color ?: maxOf(top, bottom))
    val appliedContrast = 1f + (contrast - 1f) * (color ?: maxOf(top, bottom))

    val hasColorBoost get() = appliedSaturation != 1f || appliedContrast != 1f

    val isOff get() = !hasBlur && !hasColorBoost
}
