package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.FrameTextureLayout
import me.magnum.melonds.domain.model.render.TiltShift
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Times the passes of a [PassChain] on the GPU (debug.melonade.gltimers); GL thread only. */
interface PassTimer {
    /** The pass [name], which draws [texels] texels, starts here and lasts until the next one or the screen draw. */
    fun startPass(name: String, texels: Int)

    /** The running pass draws [texels] more. */
    fun addTexels(texels: Int)
}

/** The running input of a [VideoFilterPipeline]'s passes, their quad and the GL state saved around them; GL thread only. */
internal class PassChain(gpuMemory: KotlinGpuMemory) {
    // The next pass's input and whether the state below is saved yet, while VideoFilterPipeline.renderPrePasses() runs
    var inputTexture = 0
    var inputWidth = 0
    var inputHeight = 0
    // The frame's rows and guard band in DS pixels, for the passes' shaders.
    var inputLayout = FrameTextureLayout(0)
    var inputTopScreenGuard = FrameGuard.NONE
    // What the Lua effects start from, which keeps the bottom screen for the screen draw, so no pass writes it; 0 before them
    var bottomTexture = 0
    // What each pass draws of its target while there are Lua effects
    val regions = PassRegions()
    var isStateSaved = false
    // Null unless this frame's passes are timed
    var timer: PassTimer? = null
    // What the passes draw of their targets between beginRegion() and endRegion(), null for all
    private var region: PassRegion? = null

    // GL state saved around the pre-passes, allocated once to avoid garbage on every frame
    private val savedViewport = IntArray(4)
    private val savedInt = IntArray(1)
    private var savedDrawFramebuffer = 0
    private var savedReadFramebuffer = 0
    private var savedBlendEnabled = false
    private val savedScissor = IntArray(4)
    private var savedScissorEnabled = false

    // The full-size targets that the passes which keep the input's size write in turn; the third is only made when bottomTexture is one of them
    private val sharedTargets = arrayOf(PassTarget(gpuMemory), PassTarget(gpuMemory), PassTarget(gpuMemory))

    // Full-target quad shared by all the pre-passes, created on first use
    private var quadVao = 0
    private var quadVbo = 0

    /** Draws the current input through [pass], into a shared target if [isShared] (scale 1 only), all of it or [region] and [otherRegion]; returns false if it can't be drawn to. */
    fun renderPass(
        pass: PrePass,
        topScreenWidth: Int,
        isBottomScreenWide: Boolean,
        tiltShift: TiltShift?,
        isShared: Boolean,
        region: PassRegion? = null,
        otherRegion: PassRegion? = null,
    ): Boolean {
        beginPasses()
        val outputWidth = inputWidth * pass.scale
        val outputHeight = inputHeight * pass.scale
        val target = if (isShared) nextTarget() else pass.target
        if (!target.prepare(outputWidth, outputHeight)) {
            return false
        }
        GLES30.glViewport(0, 0, outputWidth, outputHeight)
        if (region != null) {
            beginRegion(region)
        }
        pass.renderTo(target, inputTexture, inputWidth, inputHeight, topScreenWidth, isBottomScreenWide, this) {
            if (tiltShift != null) {
                it.setTiltShift(tiltShift)
            }
        }
        if (otherRegion != null) {
            beginRegion(otherRegion)
            timer?.addTexels(otherRegion.width * otherRegion.height)
            GLES30.glDrawArrays(GLES30.GL_TRIANGLE_STRIP, 0, 4)
        }
        endRegion()
        inputTexture = target.texture
        inputWidth = outputWidth
        inputHeight = outputHeight
        return true
    }

    /** Makes the passes draw only [region] of their targets until [endRegion]; the rest of a target is undefined then. */
    fun beginRegion(region: PassRegion) {
        this.region = region
        GLES30.glEnable(GLES30.GL_SCISSOR_TEST)
        GLES30.glScissor(region.left, region.top, region.width, region.height)
    }

    fun endRegion() {
        region = null
        GLES30.glDisable(GLES30.GL_SCISSOR_TEST)
    }

    /** Tells [timer] that the pass [name] into [target] starts. */
    fun timePass(name: String, target: PassTarget) {
        val timer = timer ?: return
        val region = region
        timer.startPass(name, if (region != null) region.width * region.height else target.width * target.height)
    }

    /** A shared target that isn't the current input or [bottomTexture], for a pass that keeps the input's size; prepare it at that size. */
    fun nextTarget(): PassTarget = sharedTargets.first { it.texture == 0 || it.texture != inputTexture && it.texture != bottomTexture }

    /** A shared target for the pass after the one that writes [target], which reads that one only. */
    fun targetAfter(target: PassTarget): PassTarget = sharedTargets.first { it !== target && (it.texture == 0 || it.texture != bottomTexture) }

    /** Saves the GL state the passes change and binds their quad. */
    fun beginPasses() {
        if (isStateSaved) {
            return
        }
        saveState()
        isStateSaved = true
        GLES30.glDisable(GLES30.GL_BLEND)
        GLES30.glDisable(GLES30.GL_SCISSOR_TEST)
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

    // Only the state that the renderer doesn't set again before drawing: the target (the surface), its viewport, scissor and blending
    fun saveState() {
        GLES30.glGetIntegerv(GLES30.GL_DRAW_FRAMEBUFFER_BINDING, savedInt, 0)
        savedDrawFramebuffer = savedInt[0]
        GLES30.glGetIntegerv(GLES30.GL_READ_FRAMEBUFFER_BINDING, savedInt, 0)
        savedReadFramebuffer = savedInt[0]
        GLES30.glGetIntegerv(GLES30.GL_VIEWPORT, savedViewport, 0)
        savedBlendEnabled = GLES30.glIsEnabled(GLES30.GL_BLEND)
        GLES30.glGetIntegerv(GLES30.GL_SCISSOR_BOX, savedScissor, 0)
        savedScissorEnabled = GLES30.glIsEnabled(GLES30.GL_SCISSOR_TEST)
    }

    fun restoreState() {
        GLES30.glBindFramebuffer(GLES30.GL_DRAW_FRAMEBUFFER, savedDrawFramebuffer)
        GLES30.glBindFramebuffer(GLES30.GL_READ_FRAMEBUFFER, savedReadFramebuffer)
        GLES30.glViewport(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3])
        if (savedBlendEnabled) {
            GLES30.glEnable(GLES30.GL_BLEND)
        }
        GLES30.glScissor(savedScissor[0], savedScissor[1], savedScissor[2], savedScissor[3])
        if (savedScissorEnabled) {
            GLES30.glEnable(GLES30.GL_SCISSOR_TEST)
        } else {
            GLES30.glDisable(GLES30.GL_SCISSOR_TEST)
        }
    }
}

/** Binds the frame's depth texture, or another whose bytes can't be mixed, on [unit], nearest, and leaves unit 0 active. */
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
