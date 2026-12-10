package me.magnum.melonds.domain.model.render

/** What a script's melon.screen.sun() asks for; immutable so the render thread reads it lock-free. */
data class Sun(
    val strength: Float,
    val directionX: Float = 0.50f,
    val directionY: Float = 0.83f,
    val directionZ: Float = 0.26f,
    val upX: Float = 0.0006f,
    val upY: Float = 0.607f,
    val upZ: Float = 0.794f,
    val length: Float = 96f,
    val steps: Int = 64,
    val bias: Float = 1f,
    val softness: Float = 1.5f,
    val color: Int = 0x33384F,
    val near: Float = 0f,
) {
    val isOff get() = strength <= 0f || steps <= 0 || length <= 0f
}
