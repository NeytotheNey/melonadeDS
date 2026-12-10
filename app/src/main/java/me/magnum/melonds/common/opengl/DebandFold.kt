package me.magnum.melonds.common.opengl

/** True when deband can fold into the screen shader and the screens draw fewer pixels than texels. */
fun shouldFoldDeband(
    isSwitchOn: Boolean,
    canFilterFold: Boolean,
    isLuaEffectActive: Boolean,
    drawnPixels: Long,
    frameTexels: Long,
): Boolean {
    return isSwitchOn && canFilterFold && !isLuaEffectActive && drawnPixels in 1 until frameTexels
}
