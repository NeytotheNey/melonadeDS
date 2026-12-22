package me.magnum.melonds.ui.emulator.render

import android.opengl.GLES30
import me.magnum.melonds.common.opengl.Shader
import me.magnum.melonds.common.opengl.ShaderFactory
import me.magnum.melonds.common.opengl.shaders.ScreenShaders
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.ui.emulator.FLOATS_PER_VERTEX
import me.magnum.melonds.ui.emulator.setScreenVertexAttributes
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.roundToInt

// Screen shadow: radius as a share of the screen's shorter side with a minimum in surface pixels, and alpha at the screen's edge
private const val SHADOW_RADIUS_FACTOR = 0.06f
private const val SHADOW_MIN_RADIUS = 8
private const val SHADOW_STRENGTH = 0.6f

/** DSRenderer's shadows around the drawn screens: their vertex buffer, shader and the rects they were built for; GL thread only. */
internal class ScreenShadowLayer {

    private lateinit var shadowShader: Shader

    // Made by DSRenderer with its other buffers in one call, and deleted the same way
    var shadowsVbo = 0
        private set
    var shadowsVao = 0
        private set
    private var shadowIndices = 0

    // The drawn rects the shadows were last built for, so a camera move that keeps them skips the shadows
    private var shadowTopRect: Rect? = null
    private var shadowBottomRect: Rect? = null

    // The surface size, as DSRenderer.onSurfaceChanged got it
    private var width = 0f
    private var height = 0f

    fun setBuffers(vbo: Int, vao: Int) {
        shadowsVbo = vbo
        shadowsVao = vao
    }

    fun createShader() {
        shadowShader = ShaderFactory.createShaderProgram(ScreenShaders.ScreenShadowShader)
    }

    fun deleteShader() {
        shadowShader.delete()
    }

    fun onSurfaceChanged(width: Int, height: Int) {
        this.width = width.toFloat()
        this.height = height.toFloat()
    }

    /** Whether the shadows were last built for screens drawn at [drawnTopScreenRect] and [drawnBottomScreenRect]. */
    fun isBuiltFor(drawnTopScreenRect: Rect?, drawnBottomScreenRect: Rect?): Boolean {
        return drawnTopScreenRect == shadowTopRect && drawnBottomScreenRect == shadowBottomRect
    }

    fun draw() {
        if (shadowIndices > 0) {
            renderScreenShadows()
        }
    }

    private fun screenXToViewportX(x: Int): Float {
        return (x / width) * 2f - 1f
    }

    private fun screenYToViewportY(y: Int): Float {
        return 1f - y / height * 2f
    }

    /** [drawnTopScreenRect] and [drawnBottomScreenRect]: where each screen is drawn, wider than its rect in widescreen. */
    fun updateShadowCoordinates(drawnTopScreenRect: Rect?, drawnBottomScreenRect: Rect?, drawnTopAlpha: Float, bottomAlpha: Float, isShadowOn: Boolean) {
        shadowTopRect = drawnTopScreenRect
        shadowBottomRect = drawnBottomScreenRect
        // Empty when the setting is off, so nothing is drawn
        val shadowVertexData = if (isShadowOn) {
            listOfNotNull(
                drawnTopScreenRect?.let { buildShadowVertexData(it, drawnTopAlpha) },
                drawnBottomScreenRect?.let { buildShadowVertexData(it, bottomAlpha) },
            )
        } else {
            emptyList()
        }

        val vertexBufferSize = shadowVertexData.sumOf { it.size } * Float.SIZE_BYTES
        val vertexBuffer = ByteBuffer.allocateDirect(vertexBufferSize)
            .order(ByteOrder.nativeOrder())
            .asFloatBuffer()
            .apply {
                shadowVertexData.forEach { put(it) }
                position(0)
            }

        GLES30.glBindVertexArray(shadowsVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, shadowsVbo)
        GLES30.glBufferData(GLES30.GL_ARRAY_BUFFER, vertexBufferSize, vertexBuffer, GLES30.GL_STATIC_DRAW)
        shadowIndices = vertexBuffer.capacity() / FLOATS_PER_VERTEX
    }

    private fun buildShadowVertexData(rect: Rect, alpha: Float): FloatArray {
        val radius = (minOf(rect.width, rect.height) * SHADOW_RADIUS_FACTOR).roundToInt().coerceAtLeast(SHADOW_MIN_RADIUS)
        val shadowAlpha = alpha * SHADOW_STRENGTH

        // 3x3 grid of cells around the screen minus the center; each vertex carries its distance outside the screen in radii
        val xs = intArrayOf(rect.x - radius, rect.x, rect.x + rect.width, rect.x + rect.width + radius)
        val ys = intArrayOf(rect.y - radius, rect.y, rect.y + rect.height, rect.y + rect.height + radius)
        val distances = floatArrayOf(1f, 0f, 0f, 1f)

        val vertexData = FloatArray(8 * 6 * FLOATS_PER_VERTEX) // 8 cells, 6 vertices each
        var offset = 0
        for (row in 0 until 3) {
            for (column in 0 until 3) {
                if (row == 1 && column == 1) {
                    continue
                }

                val left = screenXToViewportX(xs[column])
                val right = screenXToViewportX(xs[column + 1])
                val top = screenYToViewportY(ys[row])
                val bottom = screenYToViewportY(ys[row + 1])
                val leftDistance = distances[column]
                val rightDistance = distances[column + 1]
                val topDistance = distances[row]
                val bottomDistance = distances[row + 1]

                // Same vertex order as the screens
                floatArrayOf(
                    // Position    Distance outside                Alpha
                    left, bottom,  leftDistance, bottomDistance,   shadowAlpha,
                    left, top,     leftDistance, topDistance,      shadowAlpha,
                    right, top,    rightDistance, topDistance,     shadowAlpha,
                    left, bottom,  leftDistance, bottomDistance,   shadowAlpha,
                    right, top,    rightDistance, topDistance,     shadowAlpha,
                    right, bottom, rightDistance, bottomDistance,  shadowAlpha,
                ).copyInto(vertexData, offset)
                offset += 6 * FLOATS_PER_VERTEX
            }
        }
        return vertexData
    }

    private fun renderScreenShadows() {
        GLES30.glDisable(GLES30.GL_DEPTH_TEST)
        GLES30.glEnable(GLES30.GL_BLEND)
        GLES30.glBlendFunc(GLES30.GL_SRC_ALPHA, GLES30.GL_ONE_MINUS_SRC_ALPHA)

        GLES30.glBindVertexArray(shadowsVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, shadowsVbo)

        shadowShader.use()
        setScreenVertexAttributes(shadowShader)

        GLES30.glDrawArrays(GLES30.GL_TRIANGLES, 0, shadowIndices)
    }
}
