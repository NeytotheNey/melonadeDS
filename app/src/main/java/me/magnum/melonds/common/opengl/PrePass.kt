package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.FrameTextureLayout

private const val TAG = "VideoFilterPipeline"
private val COLOR_ATTACHMENTS = intArrayOf(GLES30.GL_COLOR_ATTACHMENT0)

/** One pass of a [VideoFilterPipeline], [scale] times its input on each axis, into a texture of its own; GL thread only. */
internal class PrePass(private val shader: Shader, val scale: Int, val nativeResolutionOnly: Boolean, private val gpuMemory: KotlinGpuMemory) {
    private var framebuffer = 0
    var texture = 0
        private set
    private var width = 0
    private var height = 0
    private var isFramebufferComplete = false
    private var textureBytes = 0L

    /** Makes sure the target has the given size and returns whether its framebuffer can be drawn to. */
    fun prepareTarget(width: Int, height: Int): Boolean {
        if (texture != 0 && width == this.width && height == this.height) {
            return isFramebufferComplete
        }

        deleteTarget()
        this.width = width
        this.height = height

        val ids = IntArray(1)
        GLES30.glGenTextures(1, ids, 0)
        texture = ids[0]
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, texture)
        GLES30.glTexImage2D(GLES30.GL_TEXTURE_2D, 0, GLES30.GL_RGBA8, width, height, 0, GLES30.GL_RGBA, GLES30.GL_UNSIGNED_BYTE, null)
        textureBytes = width.toLong() * height * 4
        gpuMemory.add(textureBytes)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_S, GLES30.GL_CLAMP_TO_EDGE)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_T, GLES30.GL_CLAMP_TO_EDGE)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_LINEAR)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, GLES30.GL_LINEAR)

        GLES30.glGenFramebuffers(1, ids, 0)
        framebuffer = ids[0]
        GLES30.glBindFramebuffer(GLES30.GL_FRAMEBUFFER, framebuffer)
        GLES30.glFramebufferTexture2D(GLES30.GL_FRAMEBUFFER, GLES30.GL_COLOR_ATTACHMENT0, GLES30.GL_TEXTURE_2D, texture, 0)

        val status = GLES30.glCheckFramebufferStatus(GLES30.GL_FRAMEBUFFER)
        isFramebufferComplete = status == GLES30.GL_FRAMEBUFFER_COMPLETE
        if (!isFramebufferComplete) {
            Log.e(TAG, "Pre-pass framebuffer incomplete (${width}x$height): status=0x${status.toString(16)}")
        }

        return isFramebufferComplete
    }

    /** Draws the input through this pass's shader into the target, [setUniforms] setting the pass's own; the caller sets quad, viewport and blending. */
    inline fun render(
        inputTexture: Int,
        inputWidth: Int,
        inputHeight: Int,
        topScreenWidth: Int,
        layout: FrameTextureLayout,
        isBottomScreenWide: Boolean,
        topScreenGuard: FrameGuard,
        setUniforms: (Shader) -> Unit,
    ) {
        val shader = beginRender(inputTexture, inputWidth, inputHeight, topScreenWidth, layout, isBottomScreenWide, topScreenGuard)
        setUniforms(shader)
        GLES30.glDrawArrays(GLES30.GL_TRIANGLE_STRIP, 0, 4)
    }

    /** Binds the target, the shader and the input with the uniforms every pass has; returns the shader for [render]. */
    fun beginRender(
        inputTexture: Int,
        inputWidth: Int,
        inputHeight: Int,
        topScreenWidth: Int,
        layout: FrameTextureLayout,
        isBottomScreenWide: Boolean,
        topScreenGuard: FrameGuard,
    ): Shader {
        GLES30.glBindFramebuffer(GLES30.GL_FRAMEBUFFER, framebuffer)
        // The quad covers every texel, so the old contents never have to be loaded
        GLES30.glInvalidateFramebuffer(GLES30.GL_FRAMEBUFFER, 1, COLOR_ATTACHMENTS, 0)

        shader.use()
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, inputTexture)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, shader.textureFiltering)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, shader.textureFiltering)
        GLES30.glVertexAttribPointer(shader.attribPos, 2, GLES30.GL_FLOAT, false, 4 * Float.SIZE_BYTES, 0)
        GLES30.glVertexAttribPointer(shader.attribUv, 2, GLES30.GL_FLOAT, false, 4 * Float.SIZE_BYTES, 2 * Float.SIZE_BYTES)
        GLES30.glUniform1i(shader.uniformTex, 0)
        shader.setTextureSize(inputWidth, inputHeight)
        shader.setTopScreenWidth(topScreenWidth)
        shader.setFrameLayout(layout)
        shader.setTopScreenGuard(topScreenGuard)
        shader.setBottomScreenWide(isBottomScreenWide)
        return shader
    }

    /** Fills the target with opaque black for a pass that reads its own last output; call after [prepareTarget]. */
    fun clear() {
        GLES30.glBindFramebuffer(GLES30.GL_FRAMEBUFFER, framebuffer)
        GLES30.glClearColor(0f, 0f, 0f, 1f)
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT)
    }

    fun delete() {
        shader.delete()
        deleteTarget()
    }

    private fun deleteTarget() {
        if (framebuffer != 0) {
            GLES30.glDeleteFramebuffers(1, intArrayOf(framebuffer), 0)
            framebuffer = 0
        }
        if (texture != 0) {
            GLES30.glDeleteTextures(1, intArrayOf(texture), 0)
            texture = 0
            gpuMemory.add(-textureBytes)
            textureBytes = 0
        }
        isFramebufferComplete = false
    }
}

/** A GL object built on the first [get], whose failure (null) is remembered so it isn't tried again; GL thread only. */
internal class BuiltOnce<T : Any>(private val build: () -> T?, private val destroy: (T) -> Unit) {
    /** What was built, null before the first [get], after a failure and after [delete]. */
    var value: T? = null
        private set
    private var isBuilt = false

    /** Whether the build was tried and gave nothing. */
    val hasFailed: Boolean
        get() = isBuilt && value == null

    fun get(): T? {
        if (!isBuilt) {
            isBuilt = true
            value = build()
        }
        return value
    }

    /** Deletes what was built; it isn't built again. */
    fun delete() {
        value?.let(destroy)
        value = null
    }
}
