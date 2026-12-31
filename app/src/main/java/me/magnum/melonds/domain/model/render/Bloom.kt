package me.magnum.melonds.domain.model.render

/** What a script's melon.screen.bloom(), vignette() and haze() ask for; immutable so the render thread reads it lock-free. */
data class Bloom(
    val strength: Float,
    val threshold: Float,
    val radius: Float,
    val vignette: Float,
    val vignetteSize: Float,
    val onlyThreeD: Boolean = true,
    val haze: Float = 0f,
    val hazeColor: Int = 0xDCE6F0,
    val hazeStart: Float = 0.9968f,
    val hazeFalloff: Float = 0.0008f,
    val lights: Boolean = false,
    val lightThreshold: Float = 0.65f,
    val lightStrength: Float = 1f,
) {
    /** Whether there is a glow to draw; without it only the vignette and haze run. */
    val hasBloom get() = strength > 0f && radius > 0f

    val hasVignette get() = vignette > 0f

    val hasHaze get() = haze > 0f

    /** Whether the glow takes light textures by their brightest channel, which needs the frame's depth. */
    val hasLights get() = lights && hasBloom

    /** Whether the glow waits for the frame's depth, as it would light up the 2D until then. */
    fun isGlowHeld(isDepthPending: Boolean) = onlyThreeD && isDepthPending

    val isOff get() = !hasBloom && !hasVignette && !hasHaze
}
