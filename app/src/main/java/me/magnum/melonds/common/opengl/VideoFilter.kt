package me.magnum.melonds.common.opengl

/** A screen filter: pre-passes over the frame texture, then a screen shader draws the last output. */
class VideoFilter(
    val screenShader: ShaderProgramSource,
    val prePasses: List<FilterPrePass> = emptyList(),
    val canFoldDeband: Boolean = false,
    val deband: Boolean = false,
)

/** One pre-pass, [scale] times its input; a [nativeResolutionOnly] pass is skipped when 3D is upscaled. */
class FilterPrePass(
    val name: String,
    val source: ShaderProgramSource,
    val scale: Int = 1,
    val nativeResolutionOnly: Boolean = false,
)
