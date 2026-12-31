package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.domain.model.render.Shade

private const val TAG = "VideoFilterPipeline"

/** A script's shading, one of [VideoFilterPipeline]'s effects; GL thread only. */
internal class ShadeEffect(programs: EffectPrograms, gpuMemory: KotlinGpuMemory) {
    /** What to draw with, picked before [getPasses] and [render]. */
    val choice = LitChoice(programs, ProgramSet.SHADE, ProgramSet.SHADE_LIGHTS)
    // A target that can't be made is only logged once
    private val shadePasses = EffectPasses(programs, ProgramSet.SHADE, { ShadePasses(it, gpuMemory) }, ShadePasses::deleteTargets)
    private var hasLoggedShadeTarget = false
    // Its apply pass that leaves the lights that are on lit, for bloom's lights
    private val shadeLightsApplyPass = EffectPasses(programs, ProgramSet.SHADE_LIGHTS, { PrePass(it.single(), 1, false, gpuMemory) })

    /** The passes, null while their programs are built and if that failed. */
    fun getPasses(): ShadePasses? = shadePasses.get()

    /** Shades the current input by [shade] through [passes], leaving the lights of [bloom] lit if [choice] says so; a failed target leaves the shading out. */
    fun render(chain: PassChain, passes: ShadePasses, shade: Shade, frame: PresentFrameWrapper, isBottomScreenWide: Boolean, bloom: Bloom?) {
        chain.beginPasses()
        // Without its own apply pass, the lights are shaded like the rest
        val lightsApply = if (choice.leavesLights) shadeLightsApplyPass.get() else null
        val apply = lightsApply ?: passes.apply
        val target = chain.nextTarget()
        // The depth texture over the internal scale is the top half in DS pixels, wings and margin included.
        val scale = if (frame.frameHeight > 0) frame.textureHeight / frame.frameHeight else 0
        val dsWidth = frame.topScreenWidth
        val dsHeight = frame.topScreenHeight
        val depthWidth = frame.textureWidth
        val depthHeight = dsHeight * scale
        val isReady = scale > 0 && dsWidth > 0 && passes.downsample.prepareTarget(dsWidth, dsHeight) &&
                passes.horizontal.prepareTarget(dsWidth, dsHeight) && passes.vertical.prepareTarget(dsWidth, dsHeight) &&
                target.prepare(chain.inputWidth, chain.inputHeight)
        if (!isReady) {
            if (!hasLoggedShadeTarget) {
                hasLoggedShadeTarget = true
                Log.e(TAG, "A shading target can't be made, so the shading is left out")
            }
            return
        }

        GLES30.glViewport(0, 0, dsWidth, dsHeight)
        passes.downsample.render(frame.depthTextureId, depthWidth, depthHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setShade(shade)
        }
        passes.horizontal.render(passes.downsample.texture, dsWidth, dsHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setShade(shade)
        }
        passes.vertical.render(passes.horizontal.texture, dsWidth, dsHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setShade(shade)
        }

        bindDepthTexture(GLES30.GL_TEXTURE1, frame.depthTextureId)
        // Nearest too, as its bytes are a depth that can't be mixed
        bindDepthTexture(GLES30.GL_TEXTURE2, passes.vertical.texture)
        GLES30.glViewport(0, 0, chain.inputWidth, chain.inputHeight)
        chain.beginRegion(chain.regions.color)
        apply.renderTo(target, chain.inputTexture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            if (lightsApply != null && bloom != null) {
                it.setBloom(bloom)
            }
            it.setShade(shade)
        }
        chain.endRegion()
        unbindTexture(GLES30.GL_TEXTURE1)
        unbindTexture(GLES30.GL_TEXTURE2)
        chain.inputTexture = target.texture
    }

    fun delete() {
        shadePasses.delete()
    }

    // The shading's downsample and two blur passes at DS resolution, then the apply pass at the input's
    class ShadePasses(programs: List<Shader>, gpuMemory: KotlinGpuMemory) {
        val downsample = PrePass(programs[0], 1, false, gpuMemory)
        val horizontal = PrePass(programs[1], 1, false, gpuMemory)
        val vertical = PrePass(programs[2], 1, false, gpuMemory)
        val apply = PrePass(programs[3], 1, false, gpuMemory)

        fun deleteTargets() {
            downsample.deleteTarget()
            horizontal.deleteTarget()
            vertical.deleteTarget()
        }
    }
}
