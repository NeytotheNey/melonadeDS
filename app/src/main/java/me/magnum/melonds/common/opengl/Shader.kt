package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import me.magnum.melonds.domain.model.SCREEN_GAP
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.FrameTextureLayout
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift
import kotlin.math.sqrt

private const val INVALID_ATTRIBUTE = -1
private const val INVALID_UNIFORM = -1

class Shader(
    private val vertexShaderId: Int,
    private val fragmentShaderId: Int,
    private val programId: Int,
    val textureFiltering: Int,
    // The pass's name for PassTimer, empty for a screen shader
    val name: String,
) {
    val attribUv: Int
    val attribPos: Int
    val attribAlpha: Int
    val uniformTex: Int
    // Only declared by the filters that need to know the real size of the frame texture
    private val uniformTexSize: Int
    // Only declared by the filters that need to know the frame's width in DS pixels (see ShaderChunks' SCREEN_UNIFORMS)
    private val uniformTopScreenWidth: Int
    // Declared by the filters that need the frame's rows (ShaderChunks' frameLayout): where the screens' halves start and end
    private val uniformFrameLayout: Int
    // Only declared by the filters that keep their samples off the parts beside a screen's middle (see ShaderChunks' screenColumns)
    private val uniformBottomScreenWide: Int
    private val uniformTopScreenGuard: Int
    // Only declared by the tilt-shift pre-passes (see TiltShiftShaders.tiltShiftPrePassShader)
    private val uniformTiltShift: Int
    // Only declared by the tilt-shift pre-passes that apply the color boost: the blur's last one and the color-only one
    private val uniformTiltShiftBoost: Int
    private val uniformBloom: Int
    private val uniformVignette: Int
    private val uniformShownScreen: Int
    private val uniformHaze: Int
    private val uniformHazeColor: Int
    private val uniformBloomLights: Int
    private val uniformDepthOfField: Int
    private val uniformDepthFocus: Int
    private val uniformDepthProjection: Int
    private val uniformShade: Int
    private val uniformShadeColor: Int
    private val uniformSun: Int
    private val uniformSunDirection: Int
    private val uniformSunSoftness: Int
    private val uniformSunColor: Int
    private val uniformSunProjection: Int
    private val uniformSunNear: Int
    private val uniformSunInverse: Int
    private val uniformSunViewport: Int
    // Only declared by ScreenShaders.NoFilterHalvesAt1xShader and the expand pass.
    private val uniformHalvesAt1x: Int

    init {
        GLES30.glUseProgram(programId)
        attribUv = GLES30.glGetAttribLocation(programId, "vUV")
        attribPos = GLES30.glGetAttribLocation(programId, "vPos")
        attribAlpha = GLES30.glGetAttribLocation(programId, "vAlpha")
        uniformTex = GLES30.glGetUniformLocation(programId, "tex")
        uniformTexSize = GLES30.glGetUniformLocation(programId, "texSize")
        uniformTopScreenWidth = GLES30.glGetUniformLocation(programId, "topScreenWidth")
        uniformFrameLayout = GLES30.glGetUniformLocation(programId, "frameLayout")
        uniformBottomScreenWide = GLES30.glGetUniformLocation(programId, "bottomScreenWide")
        uniformTopScreenGuard = GLES30.glGetUniformLocation(programId, "topScreenGuard")
        uniformTiltShift = GLES30.glGetUniformLocation(programId, "tiltShift")
        uniformTiltShiftBoost = GLES30.glGetUniformLocation(programId, "tiltShiftBoost")
        uniformBloom = GLES30.glGetUniformLocation(programId, "bloom")
        uniformVignette = GLES30.glGetUniformLocation(programId, "vignette")
        uniformShownScreen = GLES30.glGetUniformLocation(programId, "shownScreen")
        uniformHaze = GLES30.glGetUniformLocation(programId, "haze")
        uniformHazeColor = GLES30.glGetUniformLocation(programId, "hazeColor")
        uniformBloomLights = GLES30.glGetUniformLocation(programId, "bloomLights")
        uniformDepthOfField = GLES30.glGetUniformLocation(programId, "depthOfField")
        uniformDepthFocus = GLES30.glGetUniformLocation(programId, "depthFocus")
        uniformDepthProjection = GLES30.glGetUniformLocation(programId, "depthProjection")
        uniformShade = GLES30.glGetUniformLocation(programId, "shade")
        uniformShadeColor = GLES30.glGetUniformLocation(programId, "shadeColor")
        uniformSun = GLES30.glGetUniformLocation(programId, "sun")
        uniformSunDirection = GLES30.glGetUniformLocation(programId, "sunDirection")
        uniformSunSoftness = GLES30.glGetUniformLocation(programId, "sunSoftness")
        uniformSunColor = GLES30.glGetUniformLocation(programId, "sunColor")
        uniformSunProjection = GLES30.glGetUniformLocation(programId, "sunProjection")
        uniformSunNear = GLES30.glGetUniformLocation(programId, "sunNear")
        uniformSunInverse = GLES30.glGetUniformLocation(programId, "sunInverse")
        uniformSunViewport = GLES30.glGetUniformLocation(programId, "sunViewport")
        uniformHalvesAt1x = GLES30.glGetUniformLocation(programId, "halvesAt1x")
        // Each sampler always reads the same texture unit, so the units are set once here rather than on each draw
        setSamplerUnit("tex", 0)
        setSamplerUnit("glowTex", 1)
        setSamplerUnit("depthTex", 1)
        setSamplerUnit("radiusTex", 1)
        setSamplerUnit("hazeDepthTex", 2)
        setSamplerUnit("focusTex", 2)
        setSamplerUnit("shadeDepthTex", 1)
        setSamplerUnit("shadeBlurTex", 2)
        setSamplerUnit("sunDepthTex", 1)
        setSamplerUnit("sunMaskTex", 2)
        setSamplerUnit("coordXTex", 1)
        setSamplerUnit("coordYTex", 2)
        GLES30.glUseProgram(0)
    }

    private fun setSamplerUnit(name: String, unit: Int) {
        val location = GLES30.glGetUniformLocation(programId, name)
        if (location != INVALID_UNIFORM) {
            GLES30.glUniform1i(location, unit)
        }
    }

    fun use() {
        GLES30.glUseProgram(programId)
        GLES30.glEnableVertexAttribArray(attribUv)
        GLES30.glEnableVertexAttribArray(attribPos)
        if (attribAlpha != INVALID_ATTRIBUTE) {
            GLES30.glEnableVertexAttribArray(attribAlpha)
        }
    }

    /** Sets the drawn texture's size in texels; call after [use]. */
    fun setTextureSize(width: Int, height: Int) {
        if (uniformTexSize != INVALID_UNIFORM) {
            GLES30.glUniform2f(uniformTexSize, width.toFloat(), height.toFloat())
        }
    }

    /** Sets the top screen's width in DS pixels; call after [use]. */
    fun setTopScreenWidth(width: Int) {
        if (uniformTopScreenWidth != INVALID_UNIFORM) {
            GLES30.glUniform1f(uniformTopScreenWidth, width.toFloat())
        }
    }

    /** Sets where the screens' rows are in the drawn frame; call after [use]. */
    fun setFrameLayout(layout: FrameTextureLayout) {
        if (uniformFrameLayout != INVALID_UNIFORM) {
            // V coordinates of the top half's end, the bottom screen's start and the gap's middle (past 1 in a one-screen frame), then the rows.
            val height = layout.topScreenRows
            val frameRows = layout.frameRows
            GLES30.glUniform4f(
                uniformFrameLayout,
                height / frameRows,
                (height + SCREEN_GAP) / frameRows,
                (height + SCREEN_GAP / 2) / frameRows,
                frameRows,
            )
        }
    }

    /** Sets the sun shadows' guard band (left, right, top, bottom) in DS pixels; call after [use]. */
    fun setTopScreenGuard(guard: FrameGuard) {
        if (uniformTopScreenGuard != INVALID_UNIFORM) {
            GLES30.glUniform4f(uniformTopScreenGuard, guard.left.toFloat(), guard.right.toFloat(), guard.top.toFloat(), guard.bottom.toFloat())
        }
    }

    /** Sets the part of the top half that the screens show; call after [use]. */
    fun setShownScreen(frame: PresentFrameWrapper) {
        if (uniformShownScreen != INVALID_UNIFORM) {
            GLES30.glUniform4f(uniformShownScreen, frame.shownLeft, frame.shownRight, frame.shownTop, frame.shownBottom)
        }
    }

    /** Sets whether the swapped bottom screen is the wide one; call after [use]. */
    fun setBottomScreenWide(isBottomScreenWide: Boolean) {
        if (uniformBottomScreenWide != INVALID_UNIFORM) {
            GLES30.glUniform1f(uniformBottomScreenWide, if (isBottomScreenWide) 1f else 0f)
        }
    }

    /** Sets the sharp band's edges, the blur radius and the color boost; call after [use]. */
    fun setTiltShift(tiltShift: TiltShift) {
        if (uniformTiltShift != INVALID_UNIFORM) {
            GLES30.glUniform4f(uniformTiltShift, tiltShift.bandTop, tiltShift.bandBottom, tiltShift.topRadius, tiltShift.bottomRadius)
        }
        if (uniformTiltShiftBoost != INVALID_UNIFORM) {
            GLES30.glUniform2f(uniformTiltShiftBoost, tiltShift.appliedSaturation, tiltShift.appliedContrast)
        }
    }

    /** Sets the bloom, vignette, haze and lights values; call after [use]. */
    fun setBloom(bloom: Bloom) {
        if (uniformBloom != INVALID_UNIFORM) {
            GLES30.glUniform3f(uniformBloom, bloom.strength, bloom.threshold, bloom.radius)
        }
        if (uniformVignette != INVALID_UNIFORM) {
            GLES30.glUniform2f(uniformVignette, bloom.vignette, bloom.vignetteSize)
        }
        if (uniformHaze != INVALID_UNIFORM) {
            GLES30.glUniform3f(uniformHaze, bloom.haze, bloom.hazeStart, bloom.hazeFalloff)
        }
        if (uniformHazeColor != INVALID_UNIFORM) {
            val color = bloom.hazeColor
            GLES30.glUniform3f(
                uniformHazeColor, (color shr 16 and 0xFF) / 255f, (color shr 8 and 0xFF) / 255f, (color and 0xFF) / 255f,
            )
        }
        if (uniformBloomLights != INVALID_UNIFORM) {
            GLES30.glUniform2f(uniformBloomLights, bloom.lightThreshold, bloom.lightStrength)
        }
    }

    /** Sets the depth of field values, focus and depth projection terms; call after [use]. */
    fun setDepthOfField(depthOfField: DepthOfField, focusDepth: Float, focusU: Float, focusV: Float, focusAgeStep: Float, depthProjection: FloatArray) {
        if (uniformDepthOfField != INVALID_UNIFORM) {
            GLES30.glUniform3f(uniformDepthOfField, depthOfField.appliedRadius, depthOfField.range, depthOfField.falloff)
        }
        if (uniformDepthFocus != INVALID_UNIFORM) {
            GLES30.glUniform4f(uniformDepthFocus, focusDepth, focusU, focusV, focusAgeStep)
        }
        if (uniformDepthProjection != INVALID_UNIFORM) {
            GLES30.glUniform4f(uniformDepthProjection, depthProjection[0], depthProjection[1], depthProjection[2], depthProjection[3])
        }
    }

    /** Sets the shading values; call after [use]. */
    fun setShade(shade: Shade) {
        if (uniformShade != INVALID_UNIFORM) {
            GLES30.glUniform3f(uniformShade, shade.strength, shade.radius, shade.range)
        }
        if (uniformShadeColor != INVALID_UNIFORM) {
            val color = shade.color
            GLES30.glUniform3f(
                uniformShadeColor, (color shr 16 and 0xFF) / 255f, (color shr 8 and 0xFF) / 255f, (color and 0xFF) / 255f,
            )
        }
    }

    /** Sets the sun shadow values and the depth camera they march with; call after [use]. */
    fun setSun(sun: Sun, projection: FloatArray, inverse: FloatArray, viewport: FloatArray) {
        if (uniformSun != INVALID_UNIFORM) {
            GLES30.glUniform4f(uniformSun, sun.strength, sun.length, sun.steps.toFloat(), sun.bias)
        }
        if (uniformSunDirection != INVALID_UNIFORM) {
            val length = sqrt(sun.directionX * sun.directionX + sun.directionY * sun.directionY + sun.directionZ * sun.directionZ)
            val scale = if (length > 0f) 1f / length else 0f
            GLES30.glUniform3f(uniformSunDirection, sun.directionX * scale, sun.directionY * scale, sun.directionZ * scale)
        }
        if (uniformSunSoftness != INVALID_UNIFORM) {
            GLES30.glUniform1f(uniformSunSoftness, sun.softness)
        }
        if (uniformSunColor != INVALID_UNIFORM) {
            val color = sun.color
            GLES30.glUniform3f(uniformSunColor, (color shr 16 and 0xFF) / 255f, (color shr 8 and 0xFF) / 255f, (color and 0xFF) / 255f)
        }
        if (uniformSunProjection != INVALID_UNIFORM) {
            GLES30.glUniformMatrix4fv(uniformSunProjection, 1, false, projection, 0)
        }
        if (uniformSunNear != INVALID_UNIFORM) {
            GLES30.glUniform1f(uniformSunNear, sun.near)
        }
        if (uniformSunInverse != INVALID_UNIFORM) {
            GLES30.glUniformMatrix4fv(uniformSunInverse, 1, false, inverse, 0)
        }
        if (uniformSunViewport != INVALID_UNIFORM) {
            GLES30.glUniform4f(uniformSunViewport, viewport[0], viewport[1], viewport[2], viewport[3])
        }
    }

    /** Sets which screens the frame has at 1x and their scales; call after [use]. */
    fun setHalvesAt1x(halvesAt1x: Int, scale: Int, halfScale: Int) {
        if (uniformHalvesAt1x != INVALID_UNIFORM) {
            GLES30.glUniform3i(uniformHalvesAt1x, halvesAt1x, scale, halfScale)
        }
    }

    fun delete() {
        GLES30.glDeleteShader(vertexShaderId)
        GLES30.glDeleteShader(fragmentShaderId)
        GLES30.glDeleteProgram(programId)
    }
}