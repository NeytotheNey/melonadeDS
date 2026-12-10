package me.magnum.melonds.domain.model.render

/** What a script's melon.screen.shade() asks for; immutable so the render thread reads it lock-free. */
data class Shade(
    val strength: Float,
    val radius: Float = 8f,
    val range: Float = 0.0008f,
    val color: Int = 0x33384F,
) {
    val isOff get() = strength <= 0f || radius <= 0f
}
