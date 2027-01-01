package me.magnum.melonds.common.opengl

/** True when deband can fold into the screen shader and the screens draw fewer pixels than texels; a Lua effect's passes still need the top screen's done before. */
fun shouldFoldDeband(isSwitchOn: Boolean, canFilterFold: Boolean, drawnPixels: Long, frameTexels: Long): Boolean {
    return isSwitchOn && canFilterFold && drawnPixels in 1 until frameTexels
}

/** How a surface last drew the bottom screen, kept current by its renderer; GL thread only. */
class BottomDraw {
    /** The surface pixels the draw covers, 0 when the surface doesn't show the bottom screen. */
    var pixels = 0L
    /** Whether the surface folds deband when no Lua effect is on. */
    var foldsDeband = false
}

/** Whether [draws] deband the bottom screen under a Lua effect: only if that looks as without the effect, and costs less than a pass over [passTexels]. */
fun leavesBottomDeband(draws: List<BottomDraw>, passTexels: Long): Boolean {
    var pixels = 0L
    for (i in draws.indices) {
        val draw = draws[i]
        if (draw.pixels > 0 && !draw.foldsDeband) {
            return false
        }
        pixels += draw.pixels
    }
    return pixels in 1 until passTexels
}
