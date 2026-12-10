package me.magnum.melonds.domain.model.render

/** What a script's melon.screen.depth_of_field() asks for; immutable so the render thread reads it lock-free. */
data class DepthOfField(
    val strength: Float,
    val radius: Float,
    val focusX: Float = 128f,
    val focusY: Float = 96f,
    val focusDepth: Float = -1f,
    val range: Float = 0.045f,
    val falloff: Float = 0.33f,
) {
    val isOff get() = strength <= 0f || radius <= 0f

    /** The blur's radius at full strength in DS pixels. */
    val appliedRadius get() = strength * radius
}
