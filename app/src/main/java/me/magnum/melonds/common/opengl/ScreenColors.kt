package me.magnum.melonds.common.opengl

/** The color profile of the screen shaders; [define] turns it on in ShaderProgramSource's finishColor(). */
enum class ScreenColors(val define: String?) {
    NONE(null),
    DS("COLOR_CORRECTION"),
    GBA("GBA_COLOR_CORRECTION"),
}
