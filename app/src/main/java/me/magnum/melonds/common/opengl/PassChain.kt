package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.FrameTextureLayout
import me.magnum.melonds.domain.model.render.TiltShift
import java.nio.ByteBuffer
import java.nio.ByteOrder

// Bloom bright passes for light textures, and the shade and sun apply passes that leave the lights that are on lit.
internal const val LIGHTS_DEFINE = "LIGHTS"

/** The running input of a [VideoFilterPipeline]'s passes, their quad and the GL state saved around them; GL thread only. */
internal class PassChain(gpuMemory: KotlinGpuMemory) {
    // The next pass's input and whether the state below is saved yet, while VideoFilterPipeline.renderPrePasses() runs
    var inputTexture = 0
    var inputWidth = 0
    var inputHeight = 0
    // The frame's rows and guard band in DS pixels, for the passes' shaders.
    var inputLayout = FrameTextureLayout(0)
    var inputTopScreenGuard = FrameGuard.NONE
    var isStateSaved = false

    // GL state saved around the pre-passes, allocated once to avoid garbage on every frame
    private val savedViewport = IntArray(4)
    private val savedInt = IntArray(1)
    private var savedDrawFramebuffer = 0
    private var savedReadFramebuffer = 0
    private var savedBlendEnabled = false

    // The two full-size targets that the passes which keep the input's size write in turn
    private val sharedTargets = arrayOf(PassTarget(gpuMemory), PassTarget(gpuMemory))

    // Full-target quad shared by all the pre-passes, created on first use
    private var quadVao = 0
    private var quadVbo = 0

    /** Draws the current input through [pass], into a shared target if [isShared] (scale 1 only); returns false if it can't be drawn to. */
    fun renderPass(pass: PrePass, topScreenWidth: Int, isBottomScreenWide: Boolean, tiltShift: TiltShift?, isShared: Boolean): Boolean {
        beginPasses()
        val outputWidth = inputWidth * pass.scale
        val outputHeight = inputHeight * pass.scale
        val target = if (isShared) nextTarget() else pass.target
        if (!target.prepare(outputWidth, outputHeight)) {
            return false
        }
        GLES30.glViewport(0, 0, outputWidth, outputHeight)
        pass.renderTo(target, inputTexture, inputWidth, inputHeight, topScreenWidth, inputLayout, isBottomScreenWide, inputTopScreenGuard) {
            if (tiltShift != null) {
                it.setTiltShift(tiltShift)
            }
        }
        inputTexture = target.texture
        inputWidth = outputWidth
        inputHeight = outputHeight
        return true
    }

    /** The shared target that isn't the current input, for a pass that keeps the input's size; prepare it at that size. */
    fun nextTarget(): PassTarget = otherTarget(inputTexture)

    /** The shared target that doesn't hold [texture]. */
    fun otherTarget(texture: Int): PassTarget = if (sharedTargets[0].texture != texture) sharedTargets[0] else sharedTargets[1]

    /** Saves the GL state the passes change and binds their quad. */
    fun beginPasses() {
        if (isStateSaved) {
            return
        }
        saveState()
        isStateSaved = true
        GLES30.glDisable(GLES30.GL_BLEND)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        bindQuad()
    }

    /** Binds the passes' quad, made on first use. */
    fun bindQuad() {
        if (quadVao == 0) {
            createQuad()
        }
        GLES30.glBindVertexArray(quadVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, quadVbo)
    }

    fun delete() {
        sharedTargets.forEach { it.delete() }
        if (quadVao != 0) {
            GLES30.glDeleteVertexArrays(1, intArrayOf(quadVao), 0)
            GLES30.glDeleteBuffers(1, intArrayOf(quadVbo), 0)
            quadVao = 0
            quadVbo = 0
        }
    }

    private fun createQuad() {
        // Full-target quad whose UVs map target texel centers onto source texel (quadrant) centers
        val vertexData = floatArrayOf(
            // Position  UVs
            -1f, -1f,    0f, 0f,
            1f, -1f,     1f, 0f,
            -1f, 1f,     0f, 1f,
            1f, 1f,      1f, 1f,
        )

        val vertexBufferSize = vertexData.size * Float.SIZE_BYTES
        val vertexBuffer = ByteBuffer.allocateDirect(vertexBufferSize)
            .order(ByteOrder.nativeOrder())
            .asFloatBuffer()
            .put(vertexData)
            .position(0)

        val ids = IntArray(1)
        GLES30.glGenVertexArrays(1, ids, 0)
        quadVao = ids[0]
        GLES30.glGenBuffers(1, ids, 0)
        quadVbo = ids[0]

        GLES30.glBindVertexArray(quadVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, quadVbo)
        GLES30.glBufferData(GLES30.GL_ARRAY_BUFFER, vertexBufferSize, vertexBuffer, GLES30.GL_STATIC_DRAW)
    }

    // Only the state that the renderer doesn't set again before drawing: the target (the surface), its viewport and blending
    fun saveState() {
        GLES30.glGetIntegerv(GLES30.GL_DRAW_FRAMEBUFFER_BINDING, savedInt, 0)
        savedDrawFramebuffer = savedInt[0]
        GLES30.glGetIntegerv(GLES30.GL_READ_FRAMEBUFFER_BINDING, savedInt, 0)
        savedReadFramebuffer = savedInt[0]
        GLES30.glGetIntegerv(GLES30.GL_VIEWPORT, savedViewport, 0)
        savedBlendEnabled = GLES30.glIsEnabled(GLES30.GL_BLEND)
    }

    fun restoreState() {
        GLES30.glBindFramebuffer(GLES30.GL_DRAW_FRAMEBUFFER, savedDrawFramebuffer)
        GLES30.glBindFramebuffer(GLES30.GL_READ_FRAMEBUFFER, savedReadFramebuffer)
        GLES30.glViewport(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3])
        if (savedBlendEnabled) {
            GLES30.glEnable(GLES30.GL_BLEND)
        }
    }
}

/** Binds the frame's depth texture on [unit], nearest, and leaves unit 0 active. */
internal fun bindDepthTexture(unit: Int, textureId: Int) {
    GLES30.glActiveTexture(unit)
    GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, textureId)
    GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_NEAREST)
    GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, GLES30.GL_NEAREST)
    GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
}

internal fun unbindTexture(unit: Int) {
    GLES30.glActiveTexture(unit)
    GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, 0)
    GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
}
