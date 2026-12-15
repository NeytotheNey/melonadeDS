package me.magnum.melonds.common.opengl

/** The LCD the screen shaders imitate; [define] turns its profile on in ShaderProgramSource's finishColor(). */
enum class ScreenColors(val define: String?) {
    NONE(null),
    DS("COLOR_CORRECTION"),
    GBA("GBA_COLOR_CORRECTION"),
}
