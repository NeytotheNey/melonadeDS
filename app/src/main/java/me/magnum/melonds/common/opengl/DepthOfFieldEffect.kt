package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DEPTH_CAMERA_PROJECTION
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

/** A script's depth of field, one of [VideoFilterPipeline]'s effects; GL thread only. */
internal class DepthOfFieldEffect(programs: EffectPrograms, gpuMemory: KotlinGpuMemory) {
    private val depthOfFieldPasses = EffectPasses(programs, ProgramSet.DEPTH_OF_FIELD, { DepthOfFieldPasses(it, gpuMemory) }, DepthOfFieldPasses::deleteTargets)
    private val withHaze = EffectPasses(programs, ProgramSet.DEPTH_OF_FIELD_HAZE, { HazePasses(it, gpuMemory) })

    /** The passes, null while their programs are built and if that failed. */
    fun getPasses(): DepthOfFieldPasses? = depthOfFieldPasses.get()

    /** Makes the next frame with a depth of field pick its focus afresh. */
    fun markFocusStale() {
        depthOfFieldPasses.value?.isFocusStale = true
    }

    /** Blurs the input by [depthOfField] with the depth texture on unit 1, and draws [haze]'s haze if not null; a repeated frame runs it again when another effect or the drawn part changed, which ages the focus hold. */
    fun render(chain: PassChain, passes: DepthOfFieldPasses, depthOfField: DepthOfField, frame: PresentFrameWrapper, isBottomScreenWide: Boolean, haze: Bloom?): Boolean {
        chain.beginPasses()
        val outputWidth = chain.inputWidth
        val outputHeight = chain.inputHeight
        val lastFocus = passes.lastFocus
        val focus = passes.nextFocus
        // The vertical pass reads the horizontal one's target, so it writes another shared one
        val horizontalTarget = chain.nextTarget()
        val verticalTarget = chain.targetAfter(horizontalTarget)
        val isReady = horizontalTarget.prepare(outputWidth, outputHeight) && verticalTarget.prepare(outputWidth, outputHeight) &&
                lastFocus.prepare(1, 1) && focus.prepare(1, 1) && passes.radius.prepareTarget(outputWidth, outputHeight)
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
        val hazePasses = if (haze != null) withHaze.get() else null
        val radiusTarget = passes.radius.target
        // The blur's passes read the radius no farther than the horizontal one reads the color
        chain.beginRegion(chain.regions.color)
        (hazePasses?.radius ?: passes.radius).renderTo(radiusTarget, chain.inputTexture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, isBottomScreenWide, chain) {
            it.setDepthOfField(depthOfField, passes.focusDepth, focusU, focusV, 0f, passes.depthProjection)
            if (haze != null) {
                it.setBloom(haze)
            }
        }
        // Nearest, as its two bytes can't be mixed
        bindDepthTexture(GLES30.GL_TEXTURE1, radiusTarget.texture)
        chain.beginRegion(chain.regions.blurRows)
        passes.horizontal.renderTo(horizontalTarget, chain.inputTexture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, isBottomScreenWide, chain) {
            it.setDepthOfField(depthOfField, passes.focusDepth, focusU, focusV, 0f, passes.depthProjection)
        }
        chain.beginRegion(chain.regions.output)
        (hazePasses?.vertical ?: passes.vertical).renderTo(
            verticalTarget, horizontalTarget.texture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, isBottomScreenWide, chain,
        ) {
            it.setDepthOfField(depthOfField, passes.focusDepth, focusU, focusV, 0f, passes.depthProjection)
            if (haze != null) {
                it.setBloom(haze)
            }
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
        passes.focus.renderTo(focus, passes.lastFocus.texture, 1, 1, topScreenWidth, isBottomScreenWide, chain) {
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

    // The passes that take the haze too, which write the same targets as the ones without
    private class HazePasses(programs: List<Shader>, gpuMemory: KotlinGpuMemory) {
        val radius = PrePass(programs[0], 1, false, gpuMemory)
        val vertical = PrePass(programs[1], 1, false, gpuMemory)
    }

    // The focus pass with two targets, each frame's focus drawn into one from the last frame's in the other, then the radius and the blur's two passes.
    class DepthOfFieldPasses(programs: List<Shader>, gpuMemory: KotlinGpuMemory) {
        val focus = PrePass(programs[0], 1, false, gpuMemory)
        val radius = PrePass(programs[1], 1, false, gpuMemory)
        val horizontal = PrePass(programs[2], 1, false, gpuMemory)
        val vertical = PrePass(programs[3], 1, false, gpuMemory)
        private val focusA = PassTarget(gpuMemory)
        private val focusB = PassTarget(gpuMemory)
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

        fun deleteTargets() {
            focusA.delete()
            focusB.delete()
            radius.deleteTarget()
        }
    }
}
