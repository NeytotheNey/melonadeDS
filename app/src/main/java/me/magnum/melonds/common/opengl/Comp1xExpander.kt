package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.ScreenShaders
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import java.nio.ByteBuffer
import java.nio.ByteOrder

private const val TAG = "VideoFilterPipeline"

/** GPU::Comp1x frames for a [VideoFilterPipeline]: the 1x shader with its coordinate textures, or the expand pass and its cache; GL thread only. */
internal class Comp1xExpander(private val screenColors: ScreenColors, private val gpuMemory: KotlinGpuMemory) {
    private val halvesAt1xShader = BuiltOnce({
        ShaderFactory.createShaderProgramOrNull(ScreenShaders.NoFilterHalvesAt1xShader, screenColors).also {
            if (it == null) {
                Log.e(TAG, "The 1x screen shader failed to build")
            }
        }
    }, Shader::delete)
    private val expandPass = BuiltOnce({
        ShaderFactory.createShaderProgramOrNull(ScreenShaders.ExpandHalvesAt1xPrePassShader, name = "ExpandHalvesAt1xPrePassShader")?.let { PrePass(it, 1, false, gpuMemory) }.also {
            if (it == null) {
                Log.e(TAG, "The 1x expand shader failed to build")
            }
        }
    }, PrePass::delete)
    // The frame the expand pass's target holds, as frame pacing presents the same frame more than once (and again and again while paused)
    private var expandedFrameTextureId = 0
    private var expandedFrameSequence = 0L
    private var expandedHalvesAt1x = 0
    private var expandedHalfScaleAt1x = 1
    private var expandedWidth = 0
    private var expandedHeight = 0
    // The 1x shader's coordinate textures (R16UI, see bindHalvesAt1xCoordinates), for frames of coordinatesWidth x coordinatesHeight
    private val coordinateTextures = IntArray(2)
    private var coordinatesWidth = 0
    private var coordinatesHeight = 0

    /** Whether the 1x shader was built and failed. */
    val hasHalvesAt1xShaderFailed: Boolean
        get() = halvesAt1xShader.hasFailed

    /** The no-filter shader for frames with screens at 1x, built on first ask; null if it fails. */
    fun getHalvesAt1xShader(): Shader? = halvesAt1xShader.get()

    /** Binds the 1x shader's coordinate textures on units 1 and 2 for a [width] x [height] frame. */
    fun bindHalvesAt1xCoordinates(width: Int, height: Int) {
        if (coordinateTextures[0] == 0) {
            GLES30.glGenTextures(2, coordinateTextures, 0)
        }
        val isResized = width != coordinatesWidth || height != coordinatesHeight
        val coordinates = if (isResized) {
            val count = maxOf(width, height, 1)
            ByteBuffer.allocateDirect(count * Short.SIZE_BYTES).order(ByteOrder.nativeOrder()).asShortBuffer().apply {
                for (i in 0 until count) {
                    put(i.toShort())
                }
                position(0)
            }
        } else {
            null
        }
        val savedAlignment = IntArray(1)
        if (coordinates != null) {
            GLES30.glGetIntegerv(GLES30.GL_UNPACK_ALIGNMENT, savedAlignment, 0)
            GLES30.glPixelStorei(GLES30.GL_UNPACK_ALIGNMENT, 2)
        }
        for (axis in 0..1) {
            GLES30.glActiveTexture(GLES30.GL_TEXTURE1 + axis)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, coordinateTextures[axis])
            if (coordinates != null) {
                GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_NEAREST)
                GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, GLES30.GL_NEAREST)
                GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_S, GLES30.GL_CLAMP_TO_EDGE)
                GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_T, GLES30.GL_CLAMP_TO_EDGE)
                GLES30.glTexImage2D(
                    GLES30.GL_TEXTURE_2D, 0, GLES30.GL_R16UI, if (axis == 0) width else 1, if (axis == 0) 1 else height, 0, GLES30.GL_RED_INTEGER,
                    GLES30.GL_UNSIGNED_SHORT, coordinates,
                )
            }
        }
        if (coordinates != null) {
            GLES30.glPixelStorei(GLES30.GL_UNPACK_ALIGNMENT, savedAlignment[0])
            coordinatesWidth = width
            coordinatesHeight = height
        }
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
    }

    /** Forgets the frame the expand pass's target holds, for the invalid frame between sessions. */
    fun forgetFrame() {
        expandedFrameSequence = 0L
    }

    /** Expands [frame]'s 1x screens into the full frame, or returns the frame's own texture on failure, which marks [output] incomplete. */
    fun expand(chain: PassChain, frame: PresentFrameWrapper, output: FilterOutput): Int {
        val width = frame.textureWidth
        val height = frame.textureHeight
        val pass = expandPass.get()
        if (pass == null || width <= 0 || height <= 0) {
            return frame.textureId
        }

        val isExpanded = frame.frameSequence != 0L && frame.frameSequence == expandedFrameSequence && frame.textureId == expandedFrameTextureId &&
                frame.halvesAt1x == expandedHalvesAt1x && frame.halfScaleAt1x == expandedHalfScaleAt1x && width == expandedWidth && height == expandedHeight
        if (isExpanded) {
            return pass.texture
        }

        chain.saveState()
        GLES30.glDisable(GLES30.GL_BLEND)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        chain.bindQuad()
        val isReady = pass.prepareTarget(width, height)
        if (isReady) {
            GLES30.glViewport(0, 0, width, height)
            chain.inputLayout = frame.layout
            chain.inputTopScreenGuard = frame.nativeGuard
            pass.render(frame.textureId, width, height, frame.topScreenWidth, false, chain) {
                it.setHalvesAt1x(frame.halvesAt1x, frame.scaleAt1x, frame.halfScaleAt1x)
            }
        }
        chain.restoreState()

        if (!isReady) {
            expandedFrameSequence = 0L
            output.isComplete = false
            return frame.textureId
        }
        expandedFrameTextureId = frame.textureId
        expandedFrameSequence = frame.frameSequence
        expandedHalvesAt1x = frame.halvesAt1x
        expandedHalfScaleAt1x = frame.halfScaleAt1x
        expandedWidth = width
        expandedHeight = height
        return pass.texture
    }

    fun delete() {
        halvesAt1xShader.delete()
        if (coordinateTextures[0] != 0) {
            GLES30.glDeleteTextures(2, coordinateTextures, 0)
            coordinateTextures.fill(0)
            coordinatesWidth = 0
            coordinatesHeight = 0
        }
        expandPass.delete()
    }
}
