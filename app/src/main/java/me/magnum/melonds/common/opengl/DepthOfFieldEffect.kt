package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.DepthOfFieldShaders
import me.magnum.melonds.domain.model.render.DEPTH_CAMERA_PROJECTION
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

private const val TAG = "VideoFilterPipeline"

/** A script's depth of field, one of [VideoFilterPipeline]'s effects; GL thread only. */
internal class DepthOfFieldEffect(private val gpuMemory: KotlinGpuMemory) {
    // Built the first time a script asks for a depth of field
    private val depthOfFieldPasses = BuiltOnce(::buildDepthOfFieldPasses, DepthOfFieldPasses::delete)

    /** The passes, built on the first ask; null if they can't be built. */
    fun getPasses(): DepthOfFieldPasses? = depthOfFieldPasses.get()

    /** Makes the next frame with a depth of field pick its focus afresh. */
    fun markFocusStale() {
        depthOfFieldPasses.value?.isFocusStale = true
    }

    /** Blurs the input by [depthOfField] with the depth texture on unit 1; a repeated frame runs it again when another effect changed, which ages the focus hold. */
    fun render(chain: PassChain, passes: DepthOfFieldPasses, depthOfField: DepthOfField, frame: PresentFrameWrapper, isBottomScreenWide: Boolean): Boolean {
        chain.beginPasses()
        val outputWidth = chain.inputWidth
        val outputHeight = chain.inputHeight
        val lastFocus = passes.lastFocus
        val focus = passes.nextFocus
        // The vertical pass reads the horizontal one's target, so it writes another shared one
        val horizontalTarget = chain.nextTarget()
        val verticalTarget = chain.targetAfter(horizontalTarget)
        val isReady = horizontalTarget.prepare(outputWidth, outputHeight) && verticalTarget.prepare(outputWidth, outputHeight) &&
                lastFocus.prepareTarget(1, 1) && focus.prepareTarget(1, 1)
        if (!isReady) {
            return false
        }
        if (passes.isFocusStale) {
            // No focus, and the hold expired (A = 1 is age 255), so the first frame picks its focus from the depth alone
            lastFocus.clear()
            focus.clear()
            passes.isFocusStale = false
        }

        // Focus point in the depth texture: the wings come before the native x 0, the margin before y 0.
        val topScreenWidth = frame.topScreenWidth.coerceAtLeast(1)
        val focusU = (depthOfField.focusX + frame.nativeLeft) / topScreenWidth
        val focusV = (depthOfField.focusY + frame.nativeTop) / frame.topScreenHeight
        // A script's focus depth wins over the frame's focus on the focus textures, and with neither the focus pass looks at the point
        passes.focusDepth = if (depthOfField.focusDepth >= 0f) depthOfField.focusDepth else frame.depthFocus
        // The projection's depth terms for the Z-buffer's view distances, which presentFrame() writes whenever the frame has depth
        val camera = frame.depthCamera
        passes.depthProjection[0] = camera[DEPTH_CAMERA_PROJECTION + 10]
        passes.depthProjection[1] = camera[DEPTH_CAMERA_PROJECTION + 11]
        passes.depthProjection[2] = camera[DEPTH_CAMERA_PROJECTION + 14]
        passes.depthProjection[3] = camera[DEPTH_CAMERA_PROJECTION + 15]
        GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, frame.depthTextureId)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_NEAREST)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, GLES30.GL_NEAREST)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        renderFocus(chain, passes, depthOfField, frame.topScreenWidth, isBottomScreenWide, focusU, focusV)

        GLES30.glViewport(0, 0, outputWidth, outputHeight)
        chain.beginRegion(chain.regions.blurRows)
        passes.horizontal.renderTo(horizontalTarget, chain.inputTexture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setDepthOfField(depthOfField, passes.focusDepth, focusU, focusV, 0f, passes.depthProjection)
        }
        chain.beginRegion(chain.regions.output)
        passes.vertical.renderTo(
            verticalTarget, horizontalTarget.texture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard,
        ) {
            it.setDepthOfField(depthOfField, passes.focusDepth, focusU, focusV, 0f, passes.depthProjection)
        }
        chain.endRegion()
        chain.inputTexture = verticalTarget.texture
        passes.swapFocus()
        GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, 0)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE2)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, 0)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        return true
    }

    /** Draws this frame's focus from the last one into the next focus target, bound on unit 2. */
    private fun renderFocus(chain: PassChain, passes: DepthOfFieldPasses, depthOfField: DepthOfField, topScreenWidth: Int, isBottomScreenWide: Boolean, focusU: Float, focusV: Float) {
        val focus = passes.nextFocus
        // A hold ages every other frame, so its 255 steps last about 8.5 s at 60 fps
        val focusAgeStep = if ((passes.focusFrames and 1) == 0) 1f else 0f
        passes.focusFrames++
        GLES30.glViewport(0, 0, 1, 1)
        focus.render(passes.lastFocus.texture, 1, 1, topScreenWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setDepthOfField(depthOfField, passes.focusDepth, focusU, focusV, focusAgeStep, passes.depthProjection)
        }
        // Nearest, as the focus's bytes can't be mixed either
        GLES30.glActiveTexture(GLES30.GL_TEXTURE2)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, focus.texture)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_NEAREST)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, GLES30.GL_NEAREST)
        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
    }

    fun delete() {
        depthOfFieldPasses.delete()
    }

    private fun buildDepthOfFieldPasses(): DepthOfFieldPasses? {
        val horizontal = ShaderFactory.createShaderProgramOrNull(DepthOfFieldShaders.DepthOfFieldHorizontalPrePassShader)
        val vertical = ShaderFactory.createShaderProgramOrNull(DepthOfFieldShaders.DepthOfFieldVerticalPrePassShader)
        // Two of the focus pass, since each frame's reads the last one's
        val focusA = ShaderFactory.createShaderProgramOrNull(DepthOfFieldShaders.DepthOfFieldFocusShader)
        val focusB = ShaderFactory.createShaderProgramOrNull(DepthOfFieldShaders.DepthOfFieldFocusShader)
        if (horizontal != null && vertical != null && focusA != null && focusB != null) {
            return DepthOfFieldPasses(
                PrePass(horizontal, 1, false, gpuMemory), PrePass(vertical, 1, false, gpuMemory), PrePass(focusA, 1, false, gpuMemory),
                PrePass(focusB, 1, false, gpuMemory),
            )
        }
        // The frame is drawn sharp rather than not at all
        Log.e(TAG, "Depth of field shaders failed to build, so the blur is left out")
        horizontal?.delete()
        vertical?.delete()
        focusA?.delete()
        focusB?.delete()
        return null
    }

    // The blur's two passes, and the focus pass twice: each frame's focus is drawn into one from the last frame's in the other.
    class DepthOfFieldPasses(val horizontal: PrePass, val vertical: PrePass, val focusA: PrePass, val focusB: PrePass) {
        private var isNextFocusA = true
        // Focus passes drawn, whose even ones age a hold
        var focusFrames = 0
        // Both focus targets must be cleared before the next draw: they are empty when built or stale after a stop.
        var isFocusStale = true
        // This frame's fixed focus depth (negative for none) and its projection's depth terms, set before its passes.
        var focusDepth = -1f
        val depthProjection = FloatArray(4)

        val nextFocus get() = if (isNextFocusA) focusA else focusB
        val lastFocus get() = if (isNextFocusA) focusB else focusA

        fun swapFocus() {
            isNextFocusA = !isNextFocusA
        }

        fun delete() {
            horizontal.delete()
            vertical.delete()
            focusA.delete()
            focusB.delete()
        }
    }
}
